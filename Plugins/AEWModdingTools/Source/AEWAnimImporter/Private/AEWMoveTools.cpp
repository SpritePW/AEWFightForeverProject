#include "AEWMoveTools.h"
#include "AnimImporterCore.h"
#include "AEWOwnership.h"
#include "AEWTableUtils.h"

#include "Engine/CompositeDataTable.h"
#include "Engine/DataTable.h"
#include "UObject/UnrealType.h"

static TArray<FString> RunImport(const TArray<FString>& Files, const FAnimImportRequest& Request)
{
	TArray<FString> Log;
	TArray<UObject*> Assets;
	const bool bGood = AnimImporter::Import(Files, Request, Assets, Log);
	for (const FString& Line : Log)
	{
		UE_LOG(LogAEWAnimImporter, Log, TEXT("%s"), *Line);
	}
	if (!bGood)
	{
		Log.Add(TEXT("ERROR: not everything was imported."));
	}
	return Log;
}

TArray<FString> UAEWMoveTools::ImportAnimations(const TArray<FString>& Files, const FString& SetName, float PlayRate, bool bLoop, bool bRootMotion, bool bUpdateExisting)
{
	FAnimImportRequest Request;
	Request.SetName = SetName;
	Request.PlayRate = PlayRate;
	Request.bLoop = bLoop;
	Request.bRootMotion = bRootMotion;
	Request.bOverwrite = bUpdateExisting;
	return RunImport(Files, Request);
}

TArray<FString> UAEWMoveTools::ImportMove(const TArray<FString>& Files, const FString& SetName, const FString& MoveName, int32 CopyOfMove, float PlayRate, int32 HitFrame, bool bUpdateExisting, int32 ReversalHitFrame)
{
	FAnimImportRequest Request;
	Request.SetName = SetName;
	Request.PlayRate = PlayRate;
	Request.Hit.Frame = HitFrame;
	Request.ReversalHitFrame = ReversalHitFrame;
	Request.bOverwrite = bUpdateExisting;
	Request.bAddMove = true;
	Request.MoveName = MoveName;
	Request.MoveTemplate = CopyOfMove;
	return RunImport(Files, Request);
}

bool UAEWMoveTools::SetTableRow(UDataTable* Table, FName RowName, const TMap<FString, FString>& Values, const TMap<FString, UObject*>& Objects, UDataTable* CopyFrom, FName CopyOf, const FString& OwnerLabel)
{
	if (!Table || Cast<UCompositeDataTable>(Table) || !Table->GetRowStruct() || RowName.IsNone())
	{
		UE_LOG(LogAEWAnimImporter, Error, TEXT("SetTableRow: a plain table with a row struct is needed"));
		return false;
	}
	const UScriptStruct* Struct = Table->GetRowStruct();
	uint8* const* Old = CopyFrom && !CopyOf.IsNone() ? CopyFrom->GetRowMap().Find(CopyOf) : Table->GetRowMap().Find(RowName);
	if (CopyFrom && (CopyFrom->GetRowStruct() != Struct || !Old))
	{
		UE_LOG(LogAEWAnimImporter, Error, TEXT("SetTableRow: %s has no row %s of the same kind"), *CopyFrom->GetName(), *CopyOf.ToString());
		return false;
	}
	AEWTables::FRowBuffer Row(Struct, Old ? *Old : nullptr);
	for (const TPair<FString, FString>& Value : Values)
	{
		FString Error;
		if (!AEWTables::SetByText(Struct, Row.Memory, Value.Key, Value.Value, Error))
		{
			UE_LOG(LogAEWAnimImporter, Error, TEXT("SetTableRow: %s, row %s: %s"), *Table->GetName(), *RowName.ToString(), *Error);
			return false;
		}
	}
	for (const TPair<FString, UObject*>& Value : Objects)
	{
		const FObjectPropertyBase* Property = CastField<FObjectPropertyBase>(AEWTables::FindField(Struct, Value.Key));
		if (!Property || (Value.Value && !Value.Value->IsA(Property->PropertyClass)))
		{
			UE_LOG(LogAEWAnimImporter, Error, TEXT("SetTableRow: %s, row %s: %s can't be set"), *Table->GetName(), *RowName.ToString(), *Value.Key);
			return false;
		}
		Property->SetObjectPropertyValue_InContainer(Row.Memory, Value.Value);
	}
	AEWTables::ReplaceRow(Table, RowName, Row);
	if (!OwnerLabel.IsEmpty())
	{
		AEWOwnership::SetOwner(Table, RowName, OwnerLabel);
	}
	return true;
}

void UAEWMoveTools::RefreshTable(UDataTable* Table)
{
	if (Table)
	{
		AEWTables::RefreshComposite(Table);
	}
}

bool UAEWMoveTools::RenameTableRow(UDataTable* Table, FName OldName, FName NewName)
{
	uint8* const* Old = Table && !Cast<UCompositeDataTable>(Table) && Table->GetRowStruct() ? Table->GetRowMap().Find(OldName) : nullptr;
	if (!Old || NewName.IsNone() || Table->GetRowMap().Contains(NewName))
	{
		UE_LOG(LogAEWAnimImporter, Error, TEXT("RenameTableRow: %s can't become %s"), *OldName.ToString(), *NewName.ToString());
		return false;
	}
	const FString Owner = AEWOwnership::GetSetOwner(Table->GetPathName(), OldName);
	AEWTables::FRowBuffer Row(Table->GetRowStruct(), *Old);
	AEWTables::ReplaceRow(Table, NewName, Row);
	if (!Owner.IsEmpty())
	{
		AEWOwnership::SetOwner(Table, NewName, Owner);
	}
	AEWOwnership::ClearOwner(Table->GetPathName(), OldName);
	Table->Modify();
	Table->RemoveRow(OldName);
	Table->HandleDataTableChanged(OldName);
	Table->MarkPackageDirty();
	return true;
}
