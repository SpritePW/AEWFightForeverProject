#include "VictoryRows.h"
#include "EntranceMakerCore.h"
#include "AEWOwnership.h"
#include "AEWTableUtils.h"

#include "Engine/DataTable.h"
#include "Misc/PackageName.h"

namespace
{
	const TCHAR* const RowStart = TEXT("AEWVictory_");

	bool IdOfRow(FName Row, int32& Id)
	{
		FString Rest = Row.ToString();
		FString Number;
		if (!Rest.RemoveFromStart(RowStart) || !Rest.Split(TEXT("_"), &Number, nullptr) || !Number.IsNumeric())
		{
			return false;
		}
		Id = FCString::Atoi(*Number);
		return Id > 0;
	}

	const FStructProperty* Part(const UStruct* Struct, const TCHAR* Name)
	{
		return CastField<FStructProperty>(AEWTables::FindField(Struct, Name));
	}

	FString MontageOf(const UStruct* Struct, const uint8* Row, const TCHAR* Name)
	{
		const FStructProperty* Field = Part(Struct, Name);
		const FString Package = Field ? FPackageName::ObjectPathToPackageName(AEWTables::GetPath(Field->Struct, Field->ContainerPtrToValuePtr<void>(Row), TEXT("Animation"))) : FString();
		return Package.StartsWith(TEXT("/")) ? Package : FString();
	}

	bool WritePart(const UStruct* Struct, uint8* Row, const TCHAR* Name, const FEntranceRequest& R, const FString& Montage, FString& Error)
	{
		const FStructProperty* Field = Part(Struct, Name);
		if (!Field)
		{
			Error = FString::Printf(TEXT("%s isn't in the victory table's struct."), Name);
			return false;
		}
		void* Memory = Field->ContainerPtrToValuePtr<void>(Row);
		return AEWTables::SetByText(Field->Struct, Memory, TEXT("Location"), FString::Printf(TEXT("(X=%f,Y=%f,Z=%f)"), R.Location.X, R.Location.Y, R.Location.Z), Error)
			&& AEWTables::SetByText(Field->Struct, Memory, TEXT("Rotation"), FString::Printf(TEXT("(Pitch=0.000000,Yaw=%f,Roll=0.000000)"), R.Yaw), Error)
			&& AEWTables::SetByText(Field->Struct, Memory, TEXT("Animation"), Montage.IsEmpty() ? FString(TEXT("None")) : AEWPaths::ObjectPath(Montage), Error);
	}
}

FName VictoryRows::KeyOf(int32 Id)
{
	return FName(*FString::Printf(TEXT("V%d"), Id));
}

bool VictoryRows::IdOf(FName Key, int32& Id)
{
	FString Text = Key.ToString();
	if (!Text.RemoveFromStart(TEXT("V")) || !Text.IsNumeric())
	{
		return false;
	}
	Id = FCString::Atoi(*Text);
	return Id > 0;
}

TArray<int32> VictoryRows::Ids(const UDataTable* Table)
{
	TArray<int32> Out;
	for (const FName Row : Table ? Table->GetRowNames() : TArray<FName>())
	{
		int32 Id = 0;
		if (IdOfRow(Row, Id))
		{
			Out.AddUnique(Id);
		}
	}
	return Out;
}

TArray<FName> VictoryRows::RowsOf(const UDataTable* Table, int32 Id)
{
	return Table ? Table->GetRowNames().FilterByPredicate([Id](FName Row) { int32 Other = 0; return IdOfRow(Row, Other) && Other == Id; }) : TArray<FName>();
}

TArray<FString> VictoryRows::TypesFor(const FEntranceRequest& R)
{
	TArray<FString> Out;
	const bool bGroup = R.Kind != EEntranceKind::Single;
	const auto Add = [&Out, &R, bGroup](const TCHAR* Who, bool bWanted, bool bExploding)
	{
		for (int32 Title = 0; bWanted && Title < 2; ++Title)
		{
			if (Title ? R.bTitleMatches : R.bNormalMatches)
			{
				const FString Type = FString::Printf(TEXT("%s_%s_%s"), bGroup ? TEXT("Tag") : TEXT("Single"), Who, Title ? TEXT("Champion") : TEXT("Normal"));
				Out.Add(Type);
				if (bExploding)
				{
					Out.Add(Type + TEXT("_EBWD"));
				}
			}
		}
	};
	Add(TEXT("Male"), R.bMen, true);
	Add(TEXT("Female"), R.bWomen, true);
	Add(TEXT("Mixed"), bGroup && R.bMen && R.bWomen, false);
	return Out;
}

bool VictoryRows::Read(const UDataTable* Table, int32 Id, FEntranceRequest& R, FVictoryAssets& Assets)
{
	const TArray<FName> Rows = RowsOf(Table, Id);
	if (Rows.Num() == 0)
	{
		return false;
	}
	const UScriptStruct* Struct = Table->GetRowStruct();
	const uint8* First = Table->FindRowUnchecked(Rows[0]);
	Assets.Sequence = FPackageName::ObjectPathToPackageName(AEWTables::GetPath(Struct, First, TEXT("LevelSequence")));
	Assets.Winner = MontageOf(Struct, First, TEXT("Winner"));
	Assets.Partner = MontageOf(Struct, First, TEXT("Partner"));
	if (const FStructProperty* Winner = Part(Struct, TEXT("Winner")))
	{
		const void* Memory = Winner->ContainerPtrToValuePtr<void>(First);
		R.Location.InitFromString(AEWTables::GetAsText(Winner->Struct, Memory, TEXT("Location")));
		FParse::Value(*AEWTables::GetAsText(Winner->Struct, Memory, TEXT("Rotation")), TEXT("Yaw="), R.Yaw);
	}
	R.bMen = R.bWomen = R.bNormalMatches = R.bTitleMatches = false;
	for (const FName Row : Rows)
	{
		const FString Type = AEWTables::GetAsText(Struct, Table->FindRowUnchecked(Row), TEXT("Type"));
		R.bMen |= Type.Contains(TEXT("_Male_"));
		R.bWomen |= Type.Contains(TEXT("_Female_"));
		R.bNormalMatches |= Type.Contains(TEXT("_Normal"));
		R.bTitleMatches |= Type.Contains(TEXT("_Champion"));
	}
	return true;
}

bool VictoryRows::Write(UDataTable* Table, const FEntranceRequest& R, const FVictoryAssets& Assets, TArray<FName>& OutRows, TArray<FString>& Log)
{
	const UScriptStruct* Struct = Table->GetRowStruct();
	AEWTables::FRowBuffer Row(Struct);
	const TArray<FString> Types = TypesFor(R);
	FString Error;
	bool bOk = Types.Num() > 0
		&& AEWTables::SetByText(Struct, Row.Memory, TEXT("LevelSequence"), AEWPaths::ObjectPath(Assets.Sequence), Error)
		&& WritePart(Struct, Row.Memory, TEXT("Winner"), R, Assets.Winner, Error)
		&& WritePart(Struct, Row.Memory, TEXT("Partner"), R, Assets.Partner, Error)
		&& AEWTables::SetByText(Struct, Row.Memory, TEXT("WinnerCastID"), TEXT("0"), Error)
		&& AEWTables::SetByText(Struct, Row.Memory, TEXT("PartnerCastID"), TEXT("1"), Error);
	for (int32 i = 0; bOk && i < Types.Num(); ++i)
	{
		bOk = AEWTables::SetByText(Struct, Row.Memory, TEXT("Type"), Types[i], Error);
	}
	if (!bOk)
	{
		Log.Add(TEXT("ERROR: ") + (Types.Num() > 0 ? Error : FString(TEXT("no kind of match picked."))));
		return false;
	}
	OutRows.Reset();
	for (const FString& Type : Types)
	{
		OutRows.Add(FName(*FString::Printf(TEXT("%s%05d_%s_%s"), RowStart, R.EntranceID, *R.ShortName, *Type)));
	}
	for (const FName Old : RowsOf(Table, R.EntranceID))
	{
		if (!OutRows.Contains(Old))
		{
			Table->Modify();
			Table->RemoveRow(Old);
			AEWOwnership::ClearOwner(Table->GetPathName(), Old, false);
		}
	}
	for (int32 i = 0; i < Types.Num(); ++i)
	{
		AEWTables::SetByText(Struct, Row.Memory, TEXT("Type"), Types[i], Error);
		AEWTables::ReplaceRow(Table, OutRows[i], Row);
	}
	Table->MarkPackageDirty();
	Log.Add(FString::Printf(TEXT("%s: %d row(s) %s%05d_%s (Location %.0f, %.0f, %.0f, yaw %.0f)"), *Table->GetName(), OutRows.Num(), RowStart, R.EntranceID, *R.ShortName,
		R.Location.X, R.Location.Y, R.Location.Z, R.Yaw));
	return true;
}
