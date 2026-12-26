#include "EditPartMakerCore.h"
#include "EditPartMakerSettings.h"
#include "AEWTableUtils.h"
#include "AEWPackaging.h"
#include "AEWOwnership.h"
#include "AEWModdingSettings.h"

#include "AssetRegistryModule.h"
#include "DataTableEditorUtils.h"
#include "Engine/CompositeDataTable.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/Skeleton.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "ObjectTools.h"
#include "Engine/PrimaryAssetLabel.h"
#include "Misc/OutputDeviceNull.h"
#include "Misc/PackageName.h"
#include "ScopedTransaction.h"
#include "Misc/ScopedSlowTask.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include <initializer_list>

DEFINE_LOG_CATEGORY(LogAEWEditPartMaker);

#define LOCTEXT_NAMESPACE "AEWEditPartMaker"

namespace
{
	using AEWTables::FindField;
	using AEWTables::SetByText;
	using AEWTables::GetAsText;
	using AEWTables::GetInt;

	FString ShortEnum(const FString& Value)
	{
		int32 Index = INDEX_NONE;
		return Value.FindLastChar(TEXT(':'), Index) ? Value.Mid(Index + 1) : Value;
	}

	FString Quote(const FString& In)
	{
		return AEWTables::Escape(In);
	}

	UDataTable* LoadTable(const FSoftObjectPath& Path)
	{
		return AEWTables::Load(Path);
	}

	TArray<UDataTable*> GetCompositeParents(UDataTable* Table)
	{
		return AEWTables::GetParents(Table);
	}

	template <typename FuncType>
	void ForEachRow(std::initializer_list<const UDataTable*> TableList, FuncType Fn)
	{
		for (const UDataTable* Table : TableList)
		{
			if (!Table || !Table->GetRowStruct())
			{
				continue;
			}
			for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
			{
				Fn(Table, Pair.Key, Pair.Value, Table->GetRowStruct());
			}
		}
	}

	struct FFieldValue
	{
		const TCHAR* Key;
		FString Value;
	};

	using AEWTables::FRowBuffer;
	using AEWTables::ReplaceRow;

	FString MeshFolder(const USkeletalMesh* Mesh)
	{
		return Mesh ? FPackageName::GetLongPackagePath(Mesh->GetOutermost()->GetName()) : FString();
	}

	FName UnlockRowName(int32 UnlockID)
	{
		return AEWTables::UnlockRowName(UnlockID);
	}

	// The combined tables keep a copy of the rows of their parents, which doesn't follow changes made here.
	// They are built again on every load, so there is nothing to save.
	void RefreshCombinedTables(const FEditPartMakerTables& Tables)
	{
		for (UDataTable* Table : { Tables.PartsList, Tables.BaseUnlock })
		{
			if (Table)
			{
				UPackage* Package = Table->GetOutermost();
				const bool bWasDirty = Package->IsDirty();
				AEWTables::RefreshComposite(Table);
				Package->SetDirtyFlag(bWasDirty);
			}
		}
	}

	// "Name" of a category struct: (Name="WrestlerBody")
	FString CategoryName(const FString& Text)
	{
		FString Name;
		FString Rest;
		return Text.Split(TEXT("Name=\""), nullptr, &Rest) && Rest.Split(TEXT("\""), &Name, nullptr) ? Name : FString();
	}

	FString ObjectPathOf(FString Text)
	{
		Text.ReplaceInline(TEXT("\""), TEXT(""));
		Text = FPackageName::ExportTextPathToObjectPath(Text);
		return Text == TEXT("None") ? FString() : Text;
	}

	// The label the part is packaged with. Parts of the Essential Mods have one of their own.
	FString FindLabel(const FEditPartMakerTables& Tables, FName Row, const FString& PartPackage)
	{
		const FString Owner = AEWOwnership::GetSetOwner(Tables.Parts->GetPathName(), Row);
		if (!Owner.IsEmpty() && FPackageName::DoesPackageExist(Owner))
		{
			return Owner;
		}
		const FString Folder = FPackageName::GetLongPackagePath(PartPackage);
		TArray<FAssetData> InFolder;
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get().GetAssetsByPath(FName(*Folder), InFolder);
		for (const FAssetData& Asset : InFolder)
		{
			if (Asset.AssetClass == UPrimaryAssetLabel::StaticClass()->GetFName() && AEWPackaging::IsEssentialLabel(Asset.PackageName.ToString()))
			{
				return Asset.PackageName.ToString();
			}
		}
		return Folder / (TEXT("PAL_") + FPackageName::GetShortName(PartPackage));
	}

	UClass* FindWAClass()
	{
		UClass* Class = LoadObject<UClass>(nullptr, TEXT("/Script/Creation.EditWrestlerPartsAsset"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Class)
		{
			Class = FindObject<UClass>(ANY_PACKAGE, TEXT("EditWrestlerPartsAsset"));
		}
		return Class;
	}
}

bool FPartRequest::SameAs(const FPartRequest& Other) const
{
	return Mesh == Other.Mesh && RowName == Other.RowName && Label.Equals(Other.Label, ESearchCase::CaseSensitive) && Slot == Other.Slot && Gender == Other.Gender
		&& FaceType == Other.FaceType && Attire == Other.Attire && WACategory == Other.WACategory && CompatibleCategory == Other.CompatibleCategory
		&& ThumbnailPath == Other.ThumbnailPath && WAName == Other.WAName && PartsID == Other.PartsID && UnlockID == Other.UnlockID && ChunkID == Other.ChunkID;
}

FEditPartMakerTables EditPartMaker::LoadTables(TArray<FString>& OutErrors)
{
	const UEditPartMakerSettings* Settings = GetDefault<UEditPartMakerSettings>();
	FEditPartMakerTables Tables;
	Tables.Parts = LoadTable(Settings->PartsTable);
	Tables.PartsList = LoadTable(Settings->PartsListTable);
	Tables.Unlock = LoadTable(Settings->UnlockTable);
	Tables.BaseUnlock = LoadTable(Settings->BaseUnlockTable);
	Tables.Category = LoadTable(Settings->CategoryTable);

	auto Check = [&OutErrors](const UDataTable* Table, const FSoftObjectPath& Path, const TCHAR* What)
	{
		if (!Table)
		{
			OutErrors.Add(FString::Printf(TEXT("%s not found: %s"), What, *Path.ToString()));
		}
		else if (!Table->GetRowStruct())
		{
			OutErrors.Add(FString::Printf(TEXT("%s has no row struct. Is the game stub module loaded?"), *Table->GetName()));
		}
	};
	Check(Tables.Parts, Settings->PartsTable, TEXT("Parts table"));
	Check(Tables.PartsList, Settings->PartsListTable, TEXT("Parts list table"));
	Check(Tables.Unlock, Settings->UnlockTable, TEXT("Unlock table"));
	Check(Tables.BaseUnlock, Settings->BaseUnlockTable, TEXT("Base unlock table"));
	Check(Tables.Category, Settings->CategoryTable, TEXT("Category table"));
	RefreshCombinedTables(Tables);
	return Tables;
}

TArray<FString> EditPartMaker::GetEnumOptions(const UDataTable* PartsTable, const TCHAR* FieldName)
{
	TArray<FString> Out;
	if (!PartsTable || !PartsTable->GetRowStruct())
	{
		return Out;
	}
	FProperty* Prop = FindField(PartsTable->GetRowStruct(), FieldName);
	const UEnum* Enum = nullptr;
	if (FEnumProperty* EnumProp = CastField<FEnumProperty>(Prop))
	{
		Enum = EnumProp->GetEnum();
	}
	else if (FByteProperty* ByteProp = CastField<FByteProperty>(Prop))
	{
		Enum = ByteProp->Enum;
	}
	if (!Enum)
	{
		return Out;
	}
	for (int32 i = 0; i < Enum->NumEnums(); ++i)
	{
		const FString Name = Enum->GetNameStringByIndex(i);
		if (Name.EndsWith(TEXT("_MAX")) || Enum->HasMetaData(TEXT("Hidden"), i))
		{
			continue;
		}
		Out.Add(Name);
	}
	return Out;
}

TArray<FString> EditPartMaker::GetCategoryOptions(const UDataTable* CategoryTable)
{
	TArray<FString> Out;
	if (CategoryTable)
	{
		for (const FName& Name : CategoryTable->GetRowNames())
		{
			Out.Add(Name.ToString());
		}
		Out.Sort();
	}
	return Out;
}

void EditPartMaker::SuggestIds(const FEditPartMakerTables& Tables, const FString& IgnoreRow, int32& OutPartsID, int32& OutUnlockID)
{
	const UEditPartMakerSettings* Settings = GetDefault<UEditPartMakerSettings>();
	TSet<int64> UsedParts;
	TSet<int64> UsedUnlocks;
	const FName Ignore(*IgnoreRow);

	ForEachRow({ Tables.Parts, Tables.PartsList }, [&](const UDataTable*, FName RowName, const uint8* Row, const UScriptStruct* Struct)
	{
		if (!IgnoreRow.IsEmpty() && RowName == Ignore)
		{
			return;
		}
		int64 Value = 0;
		if (GetInt(Struct, Row, TEXT("PartsID"), Value)) UsedParts.Add(Value);
		if (GetInt(Struct, Row, TEXT("UnlockItemId"), Value)) UsedUnlocks.Add(Value);
	});
	ForEachRow({ Tables.Unlock, Tables.BaseUnlock }, [&](const UDataTable*, FName, const uint8* Row, const UScriptStruct* Struct)
	{
		int64 Value = 0;
		if (GetInt(Struct, Row, TEXT("UniqueID"), Value)) UsedUnlocks.Add(Value);
	});

	int64 PartsID = Settings->FirstPartsID;
	while (UsedParts.Contains(PartsID)) ++PartsID;
	int64 UnlockID = Settings->FirstUnlockID;
	while (UsedUnlocks.Contains(UnlockID) && UnlockID < Settings->LastUnlockID) ++UnlockID;

	OutPartsID = static_cast<int32>(PartsID);
	OutUnlockID = static_cast<int32>(UnlockID);
}

void EditPartMaker::FillDefaultsFromMesh(USkeletalMesh* Mesh, FPartRequest& Request)
{
	if (!Mesh)
	{
		return;
	}
	FString Base = Mesh->GetName();
	Base.RemoveFromStart(TEXT("SK_"));
	Base.RemoveFromStart(TEXT("SKM_"));

	Request.Mesh = Mesh;
	Request.RowName = Base;
	Request.Label = Base.Replace(TEXT("_"), TEXT(" ")).ToUpper();
	Request.WAName = TEXT("WA_") + Base;
}

void EditPartMaker::Validate(const FEditPartMakerTables& Tables, const FPartRequest& R, TArray<FString>& Errors, TArray<FString>& Warnings)
{
	const UEditPartMakerSettings* Settings = GetDefault<UEditPartMakerSettings>();
	if (!Tables.IsUsable())
	{
		Errors.Add(TEXT("Parts/unlock tables not loaded."));
		return;
	}

	USkeletalMesh* Mesh = R.Mesh.Get();
	if (!Mesh) Errors.Add(TEXT("No skeletal mesh selected."));
	if (R.RowName.IsEmpty() || R.RowName.Contains(TEXT(" ")) || R.RowName.Contains(TEXT(",")) || R.RowName.Contains(TEXT("\"")))
		Errors.Add(TEXT("Row name must be set, without spaces, commas or quotes."));
	if (R.WAName.IsEmpty())
		Errors.Add(TEXT("Parts name not set."));
	if (Mesh && !MeshFolder(Mesh).StartsWith(TEXT("/Game/")))
		Errors.Add(TEXT("The mesh must be under /Game/."));
	if (R.Slot.IsEmpty() || R.Gender.IsEmpty() || R.FaceType.IsEmpty() || R.Attire.IsEmpty())
		Errors.Add(TEXT("Set slot, gender, face type and attire condition."));
	if (R.Label.IsEmpty())
		Warnings.Add(TEXT("Label is empty - the menu will show a blank name."));

	const FName Row(*R.RowName);

	const bool bInParts = Tables.Parts->GetRowMap().Contains(Row);
	const bool bInList = Tables.PartsList && Tables.PartsList->GetRowMap().Contains(Row);
	if (bInParts && !R.bOverwrite)
		Errors.Add(FString::Printf(TEXT("Row '%s' already exists in %s. Tick 'Update existing' to replace it."), *R.RowName, *Tables.Parts->GetName()));
	if (bInList && !bInParts)
		Errors.Add(FString::Printf(TEXT("Row '%s' is a vanilla row in %s - choose another name."), *R.RowName, *Tables.PartsList->GetName()));

	if (R.PartsID <= 0) Errors.Add(TEXT("PartsID must be > 0."));
	TArray<FString> PartsIdUsers;
	TArray<FString> UnlockUsers;
	const FString WantedSlot = R.Slot;
	ForEachRow({ Tables.Parts, Tables.PartsList }, [&](const UDataTable*, FName RowName, const uint8* RowPtr, const UScriptStruct* Struct)
	{
		if (RowName == Row)
		{
			return;
		}
		int64 Value = 0;
		if (GetInt(Struct, RowPtr, TEXT("PartsID"), Value) && Value == R.PartsID) PartsIdUsers.AddUnique(RowName.ToString());
		if (GetInt(Struct, RowPtr, TEXT("UnlockItemId"), Value) && Value == R.UnlockID) UnlockUsers.AddUnique(RowName.ToString());

		if (R.FaceType != TEXT("Default")
			&& ShortEnum(GetAsText(Struct, RowPtr, TEXT("EditSlot"))) == WantedSlot
			&& ShortEnum(GetAsText(Struct, RowPtr, TEXT("FaceTypeCondition"))) == R.FaceType)
		{
			const FString OtherGender = ShortEnum(GetAsText(Struct, RowPtr, TEXT("GenderCondition")));
			if (OtherGender == R.Gender || OtherGender == TEXT("Any") || R.Gender == TEXT("Any"))
			{
				Warnings.Add(FString::Printf(TEXT("'%s' is also a %s part with face type %s for %s; the menu may merge them."),
					*RowName.ToString(), *WantedSlot, *R.FaceType, *OtherGender));
			}
		}
	});
	if (PartsIdUsers.Num() > 0)
		Errors.Add(FString::Printf(TEXT("PartsID %d is already used by %s."), R.PartsID, *FString::Join(PartsIdUsers, TEXT(", "))));
	if (UnlockUsers.Num() > 0)
		Errors.Add(FString::Printf(TEXT("Unlock ID %d is already used by %s."), R.UnlockID, *FString::Join(UnlockUsers, TEXT(", "))));

	if (R.UnlockID < Settings->FirstUnlockID || R.UnlockID > Settings->LastUnlockID)
		Warnings.Add(FString::Printf(TEXT("Unlock ID %d is outside the custom range %d-%d."), R.UnlockID, Settings->FirstUnlockID, Settings->LastUnlockID));
	const FName UnlockRow = UnlockRowName(R.UnlockID);
	bool bVanillaUnlock = false;
	ForEachRow({ Tables.BaseUnlock }, [&](const UDataTable*, FName RowName, const uint8* RowPtr, const UScriptStruct* Struct)
	{
		int64 Value = 0;
		if (GetInt(Struct, RowPtr, TEXT("UniqueID"), Value) && Value == R.UnlockID && !Tables.Unlock->GetRowMap().Contains(RowName))
		{
			bVanillaUnlock = true;
		}
	});
	if (bVanillaUnlock)
		Errors.Add(FString::Printf(TEXT("Unlock ID %d is a vanilla unlock row."), R.UnlockID));
	else if (Tables.Unlock->GetRowMap().Contains(UnlockRow) && !(R.bOverwrite && bInParts))
		Warnings.Add(FString::Printf(TEXT("%s already exists in %s, unused; it will be replaced."), *UnlockRow.ToString(), *Tables.Unlock->GetName()));

	if (Tables.Category)
	{
		if (!R.WACategory.IsEmpty() && R.WACategory != TEXT("None") && !Tables.Category->GetRowMap().Contains(FName(*R.WACategory)))
			Warnings.Add(FString::Printf(TEXT("Parts category '%s' isn't a row of %s; no effect."), *R.WACategory, *Tables.Category->GetName()));
		if (!R.CompatibleCategory.IsEmpty() && R.CompatibleCategory != TEXT("---") && !Tables.Category->GetRowMap().Contains(FName(*R.CompatibleCategory)))
			Warnings.Add(FString::Printf(TEXT("Compatible category '%s' is not a row of %s."), *R.CompatibleCategory, *Tables.Category->GetName()));
	}
	if (R.Slot == TEXT("Suits") && (R.WACategory.IsEmpty() || R.WACategory == TEXT("None")))
		Warnings.Add(TEXT("Suit with category None: the body won't be masked."));

	if (Tables.PartsList && !GetCompositeParents(Tables.PartsList).Contains(Tables.Parts))
		Errors.Add(FString::Printf(TEXT("%s is not a parent of %s; the game won't see the row."), *Tables.Parts->GetName(), *Tables.PartsList->GetName()));
	if (Tables.BaseUnlock && !GetCompositeParents(Tables.BaseUnlock).Contains(Tables.Unlock))
		Warnings.Add(FString::Printf(TEXT("%s is not a parent of %s - the unlock row would be ignored."), *Tables.Unlock->GetName(), *Tables.BaseUnlock->GetName()));

	if (Mesh)
	{
		const USkeleton* Skeleton = Mesh->GetSkeleton();
		if (!Skeleton)
		{
			Errors.Add(TEXT("Mesh has no skeleton."));
		}
		else if (!Skeleton->GetPathName().StartsWith(TEXT("/Game/GameData/Resources/Models/WrestlerData/")))
		{
			Warnings.Add(FString::Printf(TEXT("Mesh uses its own skeleton (%s); bone names must match the game's."), *Skeleton->GetName()));
		}
	}

	const FString WAPackage = MeshFolder(Mesh) / R.WAName;
	if (Mesh && !R.WAName.IsEmpty() && !(R.bOverwrite && bInParts) && FPackageName::DoesPackageExist(WAPackage))
		Warnings.Add(FString::Printf(TEXT("%s exists; its SkeletalMesh and Category will be updated."), *WAPackage));
}

bool EditPartMaker::MakePart(const FEditPartMakerTables& Tables, const FPartRequest& R, TArray<FString>& Log)
{
	TArray<FString> Errors;
	TArray<FString> Warnings;
	Validate(Tables, R, Errors, Warnings);
	if (Errors.Num() > 0)
	{
		for (const FString& E : Errors) Log.Add(TEXT("ERROR: ") + E);
		return false;
	}
	for (const FString& W : Warnings) Log.Add(TEXT("warning: ") + W);

	const UEditPartMakerSettings* Settings = GetDefault<UEditPartMakerSettings>();
	USkeletalMesh* Mesh = R.Mesh.Get();
	UClass* WAClass = FindWAClass();
	if (!WAClass)
	{
		Log.Add(TEXT("ERROR: EditWrestlerPartsAsset not found. Is the Creation stub module loaded?"));
		return false;
	}

	const UScriptStruct* PartsStruct = Tables.Parts->GetRowStruct();
	const UScriptStruct* UnlockStruct = Tables.Unlock->GetRowStruct();
	// A part that exists keeps its asset and label, also when its mesh is in another folder.
	const FString OldPackage = R.bOverwrite ? GetPartPackage(Tables, FName(*R.RowName)) : FString();
	const bool bKeepAsset = !OldPackage.IsEmpty() && FPackageName::GetShortName(OldPackage) == R.WAName && FPackageName::DoesPackageExist(OldPackage);
	const FString WAPackageName = bKeepAsset ? OldPackage : MeshFolder(Mesh) / R.WAName;
	int64 OldUnlockID = 0;
	const FString WAObjectPath = WAPackageName + TEXT(".") + R.WAName;
	const FString Thumb = R.ThumbnailPath.IsEmpty() ? FString(TEXT("None")) : R.ThumbnailPath;

	FString Err;
	TArray<FString> RowErrors;

	FRowBuffer PartsRow(PartsStruct);
	if (R.bOverwrite)
	{
		if (const uint8* Existing = Tables.Parts->FindRowUnchecked(FName(*R.RowName)))
		{
			PartsStruct->CopyScriptStruct(PartsRow.Memory, Existing);
			GetInt(PartsStruct, Existing, TEXT("UnlockItemId"), OldUnlockID);
		}
	}
	const FFieldValue PartsValues[] = {
		{ TEXT("UnlockItemId"), FString::FromInt(R.UnlockID) },
		{ TEXT("PartsID"), FString::FromInt(R.PartsID) },
		{ TEXT("Label"), FString::Printf(TEXT("INVTEXT(\"%s\")"), *Quote(R.Label)) },
		{ TEXT("EditSlot"), R.Slot },
		{ TEXT("Asset"), WAObjectPath },
		{ TEXT("AttireTypeCondition"), R.Attire },
		{ TEXT("GenderCondition"), R.Gender },
		{ TEXT("FaceTypeCondition"), R.FaceType },
		{ TEXT("CommpatiablePartsCategory"), FString::Printf(TEXT("(Name=\"%s\")"), *Quote(R.CompatibleCategory.IsEmpty() ? FString(TEXT("---")) : R.CompatibleCategory)) },
		{ TEXT("ThumbnailTexture"), Thumb },
	};
	for (const FFieldValue& Value : PartsValues)
	{
		if (!SetByText(PartsStruct, PartsRow.Memory, Value.Key, Value.Value, Err)) RowErrors.Add(Err);
	}

	FRowBuffer UnlockRow(UnlockStruct);
	const uint8* Template = OldUnlockID > 0 ? Tables.Unlock->FindRowUnchecked(UnlockRowName(static_cast<int32>(OldUnlockID))) : nullptr;
	if (!Template && Tables.BaseUnlock && Tables.BaseUnlock->GetRowStruct() == UnlockStruct)
	{
		Template = Tables.BaseUnlock->FindRowUnchecked(Settings->UnlockTemplateRow);
	}
	if (Template)
	{
		UnlockStruct->CopyScriptStruct(UnlockRow.Memory, Template);
	}
	else
	{
		Log.Add(FString::Printf(TEXT("warning: unlock template row %s not found; using defaults."), *Settings->UnlockTemplateRow.ToString()));
		const FFieldValue Defaults[] = {
			{ TEXT("RarityStr"), TEXT("1. Common") }, { TEXT("Rarity"), TEXT("Common") }, { TEXT("OptionalSortNo"), TEXT("-1") },
			{ TEXT("DefaultStockStatus"), TEXT("True") }, { TEXT("InStockTiming"), TEXT("-1") }, { TEXT("CurrencyType"), TEXT("Cash") },
			{ TEXT("BrandLogoAssetPath"), TEXT("None") },
		};
		for (const FFieldValue& Value : Defaults)
		{
			if (!SetByText(UnlockStruct, UnlockRow.Memory, Value.Key, Value.Value, Err)) Log.Add(TEXT("warning: ") + Err);
		}
	}
	const FFieldValue UnlockValues[] = {
		{ TEXT("UniqueID"), FString::FromInt(R.UnlockID) },
		{ TEXT("UnlockCategory"), TEXT("WrestlerParts") },
		{ TEXT("DefaultUnlocked"), TEXT("True") },
		{ TEXT("ThumbnailsAssetPath"), Thumb },
		{ TEXT("DisplayText"), FString::Printf(TEXT("INVTEXT(\"%s\")"), *Quote(R.Label)) },
		{ TEXT("DetailCategoryText"), FString::Printf(TEXT("INVTEXT(\"%s\")"), *Quote(R.Slot.ToUpper())) },
	};
	for (const FFieldValue& Value : UnlockValues)
	{
		if (!SetByText(UnlockStruct, UnlockRow.Memory, Value.Key, Value.Value, Err)) RowErrors.Add(Err);
	}

	if (RowErrors.Num() > 0)
	{
		for (const FString& E : RowErrors) Log.Add(TEXT("ERROR: ") + E);
		Log.Add(TEXT("Nothing was changed."));
		return false;
	}

	const FScopedTransaction Transaction(LOCTEXT("MakePart", "Make AEW Part"));

	UObject* WA = nullptr;
	if (FPackageName::DoesPackageExist(WAPackageName))
	{
		WA = LoadObject<UObject>(nullptr, *WAObjectPath);
		if (WA && !WA->IsA(WAClass))
		{
			Log.Add(FString::Printf(TEXT("ERROR: %s is a %s, not an EditWrestlerPartsAsset."), *WAObjectPath, *WA->GetClass()->GetName()));
			return false;
		}
	}
	if (!WA)
	{
		UPackage* Package = CreatePackage(*WAPackageName);
		Package->FullyLoad();
		WA = NewObject<UObject>(Package, WAClass, FName(*R.WAName), RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(WA);
		Log.Add(TEXT("created ") + WAObjectPath);
	}
	WA->Modify();
	if (!SetByText(WAClass, WA, TEXT("SkeletalMesh"), Mesh->GetPathName(), Err)) Log.Add(TEXT("ERROR: ") + Err);
	const FString WACategory = R.WACategory.IsEmpty() ? FString(TEXT("None")) : R.WACategory;
	if (!SetByText(WAClass, WA, TEXT("Category"), FString::Printf(TEXT("(Name=\"%s\")"), *Quote(WACategory)), Err)) Log.Add(TEXT("warning: ") + Err);
	WA->PostEditChange();
	WA->MarkPackageDirty();
	Log.Add(FString::Printf(TEXT("WA %s: SkeletalMesh=%s, Category=%s"), *R.WAName, *Mesh->GetName(), *WACategory));

	ReplaceRow(Tables.Parts, FName(*R.RowName), PartsRow);
	Log.Add(FString::Printf(TEXT("%s: row %s (PartsID %d, unlock %d, %s, %s, %s)"),
		*Tables.Parts->GetName(), *R.RowName, R.PartsID, R.UnlockID, *R.Slot, *R.Gender, *R.FaceType));

	if (OldUnlockID > 0 && OldUnlockID != R.UnlockID)
	{
		bool bUsed = false;
		ForEachRow({ Tables.Parts }, [&bUsed, OldUnlockID](const UDataTable*, FName, const uint8* Row, const UScriptStruct* Struct)
		{
			int64 Value = 0;
			bUsed |= GetInt(Struct, Row, TEXT("UnlockItemId"), Value) && Value == OldUnlockID;
		});
		const FName OldRow = UnlockRowName(static_cast<int32>(OldUnlockID));
		if (!bUsed && Tables.Unlock->GetRowMap().Contains(OldRow) && FDataTableEditorUtils::RemoveRow(Tables.Unlock, OldRow))
		{
			AEWOwnership::ClearOwner(Tables.Unlock->GetPathName(), OldRow, false);
			Log.Add(FString::Printf(TEXT("%s: removed row %s, the old unlock ID"), *Tables.Unlock->GetName(), *OldRow.ToString()));
		}
	}
	ReplaceRow(Tables.Unlock, UnlockRowName(R.UnlockID), UnlockRow);
	Log.Add(FString::Printf(TEXT("%s: row %s (default unlocked)"), *Tables.Unlock->GetName(), *UnlockRowName(R.UnlockID).ToString()));
	RefreshCombinedTables(Tables);

	TArray<UPackage*> Packages = { WA->GetOutermost(), Tables.Parts->GetOutermost(), Tables.Unlock->GetOutermost() };
	int32 PartChunk = 0;
	{
		const FString LabelPackage = bKeepAsset ? FindLabel(Tables, FName(*R.RowName), WAPackageName) : MeshFolder(Mesh) / (TEXT("PAL_") + R.WAName);
		PartChunk = AEWPackaging::ResolveChunk(LabelPackage, R.ChunkID, &Log);
		if (AEWPackaging::IsEssentialLabel(LabelPackage))
		{
			Log.Add(FString::Printf(TEXT("part of %s: package the default Essentials to get the change into the game."), *AEWPackaging::EssentialsPak()));
		}
		else
		{
			AEWPackaging::UpdateLabel(LabelPackage, PartChunk, { WA, Mesh }, true, true, Packages, &Log);
		}
		AEWOwnership::SetOwner(Tables.Parts, FName(*R.RowName), LabelPackage, false);
		AEWOwnership::SetOwner(Tables.Unlock, UnlockRowName(R.UnlockID), LabelPackage, true);
		Log.Add(FString::Printf(TEXT("rows %s and %s owned by %s"), *R.RowName, *UnlockRowName(R.UnlockID).ToString(), *AEWOwnership::ModName(LabelPackage)));
		AEWPackaging::LabelSharedTables({ Tables.Parts, Tables.PartsList, Tables.Unlock, Tables.BaseUnlock }, Packages, &Log);
	}

	if (Settings->bSaveChangesAutomatically)
	{
		FEditorFileUtils::PromptForCheckoutAndSave(Packages,  false,  false);
		Log.Add(FString::Printf(TEXT("saved %d package(s): WA, tables%s"), Packages.Num(), TEXT(", labels")));
	}

	Log.Add(FString::Printf(TEXT("%s goes in chunk %d; tables in the table chunks."), *FPackageName::GetLongPackagePath(WAPackageName), PartChunk));
	return true;
}

FString EditPartMaker::GetPartPackage(const FEditPartMakerTables& Tables, FName Row)
{
	const uint8* Data = Tables.Parts ? Tables.Parts->FindRowUnchecked(Row) : nullptr;
	if (!Data)
	{
		return FString();
	}
	FString Path = GetAsText(Tables.Parts->GetRowStruct(), Data, TEXT("Asset"));
	Path.ReplaceInline(TEXT("\""), TEXT(""));
	const FString Package = FPackageName::ObjectPathToPackageName(Path);
	return Package.StartsWith(TEXT("/Game/")) ? Package : FString();
}

FString EditPartMaker::LabelFor(const FEditPartMakerTables& Tables, const FPartRequest& R)
{
	const FString Package = GetPartPackage(Tables, FName(*R.RowName));
	if (!Package.IsEmpty() && FPackageName::GetShortName(Package) == R.WAName)
	{
		return FindLabel(Tables, FName(*R.RowName), Package);
	}
	return R.Mesh.IsValid() && !R.WAName.IsEmpty() ? MeshFolder(R.Mesh.Get()) / (TEXT("PAL_") + R.WAName) : FString();
}

bool EditPartMaker::ReadPart(const FEditPartMakerTables& Tables, FName Row, FPartRequest& R, TArray<FString>& Log)
{
	const uint8* Data = Tables.IsUsable() ? Tables.Parts->FindRowUnchecked(Row) : nullptr;
	if (!Data)
	{
		return false;
	}
	const UScriptStruct* Struct = Tables.Parts->GetRowStruct();
	const auto Number = [Struct, Data](const TCHAR* Field)
	{
		int64 Value = 0;
		GetInt(Struct, Data, Field, Value);
		return static_cast<int32>(Value);
	};
	R = FPartRequest();
	R.bOverwrite = true;
	R.RowName = Row.ToString();
	R.PartsID = Number(TEXT("PartsID"));
	R.UnlockID = Number(TEXT("UnlockItemId"));
	if (const FTextProperty* Label = CastField<FTextProperty>(FindField(Struct, TEXT("Label"))))
	{
		R.Label = Label->GetPropertyValue_InContainer(Data).ToString();
	}
	R.Slot = ShortEnum(GetAsText(Struct, Data, TEXT("EditSlot")));
	R.Attire = ShortEnum(GetAsText(Struct, Data, TEXT("AttireTypeCondition")));
	R.Gender = ShortEnum(GetAsText(Struct, Data, TEXT("GenderCondition")));
	R.FaceType = ShortEnum(GetAsText(Struct, Data, TEXT("FaceTypeCondition")));
	R.ThumbnailPath = ObjectPathOf(GetAsText(Struct, Data, TEXT("ThumbnailTexture")));
	const FString Compatible = CategoryName(GetAsText(Struct, Data, TEXT("CommpatiablePartsCategory")));
	R.CompatibleCategory = Compatible.IsEmpty() ? FString(TEXT("---")) : Compatible;
	R.WACategory = TEXT("None");

	const FString Package = GetPartPackage(Tables, Row);
	R.WAName = Package.IsEmpty() ? TEXT("WA_") + R.RowName : FPackageName::GetShortName(Package);
	UObject* WA = !Package.IsEmpty() && FPackageName::DoesPackageExist(Package) ? LoadObject<UObject>(nullptr, *(Package + TEXT(".") + R.WAName)) : nullptr;
	if (!WA)
	{
		Log.Add(FString::Printf(TEXT("warning: the parts asset of %s is missing. Pick a skeletal mesh and save to make a new one."), *R.RowName));
		return true;
	}
	const FString Category = CategoryName(GetAsText(WA->GetClass(), WA, TEXT("Category")));
	if (!Category.IsEmpty())
	{
		R.WACategory = Category;
	}
	const FString MeshPath = ObjectPathOf(GetAsText(WA->GetClass(), WA, TEXT("SkeletalMesh")));
	if (!MeshPath.IsEmpty())
	{
		R.Mesh = LoadObject<USkeletalMesh>(nullptr, *MeshPath);
	}
	if (!R.Mesh.IsValid())
	{
		Log.Add(FString::Printf(TEXT("warning: %s has no skeletal mesh. Pick one before you save."), *R.WAName));
	}
	return true;
}

void EditPartMaker::PlanDelete(const FEditPartMakerTables& Tables, const TArray<FName>& Rows, FPartDeletePlan& Plan)
{
	if (!Tables.IsUsable())
	{
		return;
	}
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	const FString ImportRoot = GetDefault<UEditPartMakerSettings>()->ImportFolder.Path + TEXT("/");
	const UScriptStruct* Struct = Tables.Parts->GetRowStruct();

	// Folders and unlock items that other parts still need.
	TSet<FString> UsedFolders;
	TSet<int64> UsedUnlocks;
	for (const TPair<FName, uint8*>& Pair : Tables.Parts->GetRowMap())
	{
		if (!Rows.Contains(Pair.Key))
		{
			UsedFolders.Add(FPackageName::GetLongPackagePath(GetPartPackage(Tables, Pair.Key)));
			int64 Unlock = 0;
			if (GetInt(Struct, Pair.Value, TEXT("UnlockItemId"), Unlock)) UsedUnlocks.Add(Unlock);
		}
	}

	for (const FName& Row : Rows)
	{
		const uint8* Data = Tables.Parts->FindRowUnchecked(Row);
		if (!Data)
		{
			continue;
		}
		const FString Package = GetPartPackage(Tables, Row);
		const FString Folder = Package.IsEmpty() ? FString() : FPackageName::GetLongPackagePath(Package);
		TArray<FAssetData> InFolder;
		if (!Folder.IsEmpty())
		{
			Registry.GetAssetsByPath(FName(*Folder), InFolder, true);
		}
		const bool bEssential = AEWPackaging::IsEssentialLabel(AEWOwnership::GetSetOwner(Tables.Parts->GetPathName(), Row))
			|| InFolder.ContainsByPredicate([](const FAssetData& Asset)
			{
				return Asset.AssetClass == UPrimaryAssetLabel::StaticClass()->GetFName() && AEWPackaging::IsEssentialLabel(Asset.PackageName.ToString());
			});
		if (bEssential)
		{
			Plan.Protected.Add(Row.ToString());
			continue;
		}

		Plan.Rows.Add(Row);
		int64 Unlock = 0;
		if (GetInt(Struct, Data, TEXT("UnlockItemId"), Unlock) && !UsedUnlocks.Contains(Unlock))
		{
			const FName UnlockRow = UnlockRowName(static_cast<int32>(Unlock));
			if (Tables.Unlock->GetRowMap().Contains(UnlockRow))
			{
				Plan.UnlockRows.AddUnique(UnlockRow);
			}
		}
		if (Folder.IsEmpty())
		{
			continue;
		}
		const bool bShared = UsedFolders.Array().ContainsByPredicate([&Folder](const FString& Used)
		{
			return Used == Folder || Used.StartsWith(Folder + TEXT("/"));
		});
		if (Folder.StartsWith(ImportRoot) && !bShared)
		{
			Plan.Folders.AddUnique(Folder);
			for (const FAssetData& Asset : InFolder)
			{
				Plan.Packages.AddUnique(Asset.PackageName.ToString());
			}
		}
		else
		{
			const FString Label = Folder / (TEXT("PAL_") + FPackageName::GetShortName(Package));
			for (const FString& Candidate : { Package, Label })
			{
				if (FPackageName::DoesPackageExist(Candidate))
				{
					Plan.Packages.AddUnique(Candidate);
					Plan.Kept.AddUnique(Folder);
				}
			}
		}
	}
}

bool EditPartMaker::DeleteParts(const FEditPartMakerTables& Tables, const FPartDeletePlan& Plan, TArray<FString>& Log)
{
	if (!Tables.IsUsable() || Plan.Rows.Num() == 0)
	{
		return false;
	}
	FScopedSlowTask Progress(2.f, LOCTEXT("DeletingParts", "Deleting parts..."));
	Progress.MakeDialog();
	Progress.EnterProgressFrame(1.f);

	// The assets first: when one can't be deleted, its row stays and it can be tried again.
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	TArray<UObject*> Objects;
	for (const FString& Package : Plan.Packages)
	{
		TArray<FAssetData> Assets;
		Registry.GetAssetsByPackageName(FName(*Package), Assets);
		for (const FAssetData& Asset : Assets)
		{
			if (UObject* Object = Asset.GetAsset())
			{
				Objects.AddUnique(Object);
			}
		}
	}
	if (Objects.Num() > 0)
	{
		const int32 Deleted = ObjectTools::ForceDeleteObjects(Objects, false);
		Log.Add(FString::Printf(TEXT("deleted %d of %d assets"), Deleted, Objects.Num()));
		if (Deleted < Objects.Num())
		{
			Log.Add(TEXT("ERROR: not every asset could be deleted, so the rows were kept. Close the editors that use them and try again."));
			return false;
		}
	}
	for (const FString& Folder : Plan.Folders)
	{
		FString Disk;
		if (FPackageName::TryConvertLongPackageNameToFilename(Folder + TEXT("/"), Disk))
		{
			TArray<FString> Left;
			IFileManager::Get().FindFilesRecursive(Left, *Disk, TEXT("*"), true, false);
			if (Left.Num() == 0)
			{
				IFileManager::Get().DeleteDirectory(*Disk, false, true);
				Registry.RemovePath(Folder);
			}
			else
			{
				Log.Add(FString::Printf(TEXT("warning: %d file(s) are left in %s"), Left.Num(), *Folder));
			}
		}
	}

	Progress.EnterProgressFrame(1.f);
	auto Remove = [&Log](UDataTable* Table, const TArray<FName>& RowNames)
	{
		Table->Modify();
		for (const FName& Row : RowNames)
		{
			if (Table->GetRowMap().Contains(Row) && FDataTableEditorUtils::RemoveRow(Table, Row))
			{
				Log.Add(FString::Printf(TEXT("%s: removed row %s"), *Table->GetName(), *Row.ToString()));
			}
			AEWOwnership::ClearOwner(Table->GetPathName(), Row, false);
		}
		Table->MarkPackageDirty();
	};
	Remove(Tables.Parts, Plan.Rows);
	Remove(Tables.Unlock, Plan.UnlockRows);
	RefreshCombinedTables(Tables);
	AEWOwnership::Save();

	TArray<UPackage*> Packages = { Tables.Parts->GetOutermost(), Tables.Unlock->GetOutermost() };
	AEWPackaging::LabelSharedTables({ Tables.Parts, Tables.PartsList, Tables.Unlock, Tables.BaseUnlock }, Packages, &Log);
	if (GetDefault<UEditPartMakerSettings>()->bSaveChangesAutomatically)
	{
		FEditorFileUtils::PromptForCheckoutAndSave(Packages, false, false);
	}
	return true;
}

#undef LOCTEXT_NAMESPACE
