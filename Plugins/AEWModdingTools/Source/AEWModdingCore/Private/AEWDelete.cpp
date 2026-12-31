#include "AEWDelete.h"
#include "AEWOwnership.h"
#include "AEWPackaging.h"
#include "AEWTableUtils.h"

#include "AssetRegistryModule.h"
#include "DataTableEditorUtils.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "Engine/PrimaryAssetLabel.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/ScopedSlowTask.h"
#include "ObjectTools.h"
#include "UObject/Package.h"

#define LOCTEXT_NAMESPACE "AEWDelete"

namespace
{
	IAssetRegistry& DeleteRegistry()
	{
		return FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	}

	UObject* LoadForDelete(const FAssetData& Asset)
	{
		const FString Package = Asset.PackageName.ToString();
		if (!StaticFindObject(UObject::StaticClass(), nullptr, *Asset.ObjectPath.ToString()))
		{
			LoadPackage(nullptr, *Package, LOAD_NoWarn | LOAD_Quiet);
		}
		UObject* Object = StaticFindObject(UObject::StaticClass(), nullptr, *Asset.ObjectPath.ToString());
		return Object && Object->GetOutermost()->GetName() == Package ? Object : nullptr;
	}

	void RemoveDeletedFolder(const FString& Folder, TArray<FString>& Log)
	{
		FString Disk;
		if (Folder.IsEmpty() || !FPackageName::TryConvertLongPackageNameToFilename(Folder + TEXT("/"), Disk))
		{
			return;
		}
		TArray<FString> Left;
		IFileManager::Get().FindFilesRecursive(Left, *Disk, TEXT("*"), true, false);
		if (Left.Num() > 0)
		{
			Log.Add(FString::Printf(TEXT("warning: %d file(s) are left in %s"), Left.Num(), *Folder));
			return;
		}
		IFileManager::Get().DeleteDirectory(*Disk, false, true);
		DeleteRegistry().RemovePath(Folder);
	}

	void CleanKeptLabel(const FString& LabelPackage, const TArray<FString>& Deleted)
	{
		UPrimaryAssetLabel* Label = LabelPackage.IsEmpty() ? nullptr : AEWPackaging::FindLabelAsset(LabelPackage);
		const int32 Removed = !Label ? 0 : Label->ExplicitAssets.RemoveAll([&Deleted](const TSoftObjectPtr<UObject>& Entry)
		{
			return Deleted.Contains(Entry.ToSoftObjectPath().GetLongPackageName());
		});
		if (Removed > 0)
		{
			Label->MarkPackageDirty();
			UEditorLoadingAndSavingUtils::SavePackages({ Label->GetOutermost() }, false);
		}
	}
}

void FAEWDeletePlan::AddRow(UDataTable* Table, FName Row)
{
	if (Table && Table->GetRowMap().Contains(Row))
	{
		Rows.AddUnique(TPair<UDataTable*, FName>(Table, Row));
	}
}

void AEWDelete::AssetsIn(const FString& Folder, TArray<FString>& Packages)
{
	TArray<FAssetData> Assets;
	DeleteRegistry().GetAssetsByPath(FName(*Folder), Assets, true);
	for (const FAssetData& Asset : Assets)
	{
		Packages.AddUnique(Asset.PackageName.ToString());
	}
}

TArray<FString> AEWDelete::UsersOf(const TArray<FString>& Packages, const TArray<UDataTable*>& IgnoreTables, bool bIgnoreAllTables)
{
	TSet<FString> Ignore(Packages);
	for (const UDataTable* Table : IgnoreTables)
	{
		if (Table)
		{
			Ignore.Add(Table->GetOutermost()->GetName());
		}
	}
	TSet<FString> Found;
	for (const FString& Package : Packages)
	{
		TArray<FName> Users;
		DeleteRegistry().GetReferencers(FName(*Package), Users);
		for (const FName& User : Users)
		{
			const FString Name = User.ToString();
			if (!Name.StartsWith(TEXT("/Game/")) || Ignore.Contains(Name) || Found.Contains(Name))
			{
				continue;
			}
			if (bIgnoreAllTables)
			{
				TArray<FAssetData> Assets;
				DeleteRegistry().GetAssetsByPackageName(User, Assets);
				if (Assets.ContainsByPredicate([](const FAssetData& Asset) { const UClass* Class = Asset.GetClass(); return Class && Class->IsChildOf(UDataTable::StaticClass()); }))
				{
					Ignore.Add(Name);
					continue;
				}
			}
			Found.Add(Name);
		}
	}
	TArray<FString> Out = Found.Array();
	Out.Sort();
	return Out;
}

bool AEWDelete::IsEssential(const TArray<FString>& Packages)
{
	return Packages.ContainsByPredicate([](const FString& Package) { return AEWPackaging::IsEssentialLabel(Package); });
}

bool AEWDelete::IsEssential(const FAEWDeletePlan& Plan)
{
	return IsEssential(Plan.Packages) || Plan.Rows.ContainsByPredicate([](const TPair<UDataTable*, FName>& Row)
	{
		return AEWPackaging::IsEssentialLabel(AEWOwnership::GetSetOwner(Row.Key->GetPathName(), Row.Value));
	});
}

FString AEWDelete::ListOf(const TArray<FString>& Lines, int32 Most)
{
	FString Out;
	for (int32 Index = 0; Index < Lines.Num() && Index < Most; ++Index)
	{
		Out += TEXT("\n") + Lines[Index];
	}
	if (Lines.Num() > Most)
	{
		Out += FString::Printf(TEXT("\nand %d more"), Lines.Num() - Most);
	}
	return Out;
}

bool AEWDelete::Ask(const FString& Question)
{
	if (GEditor && GEditor->PlayWorld)
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("Playing", "Stop playing first, then delete."));
		return false;
	}
	return FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, FText::FromString(Question + TEXT("\n\nThis can't be undone."))) == EAppReturnType::Yes;
}

bool AEWDelete::Ask(const FAEWDeletePlan& Plan)
{
	FString Message = FString::Printf(TEXT("Delete %s?\n\nTable rows: %d\nAssets: %d"), *Plan.What, Plan.Rows.Num(), Plan.Packages.Num());
	if (!Plan.Folder.IsEmpty())
	{
		Message += TEXT("\n\nThis folder goes with everything in it:\n") + Plan.Folder;
	}
	else if (Plan.Packages.Num() > 0)
	{
		Message += TEXT("\n\nThese go:") + ListOf(Plan.Packages);
	}
	for (const FString& Note : Plan.Notes)
	{
		Message += TEXT("\n\n") + Note;
	}
	if (Plan.UsedBy.Num() > 0)
	{
		Message += TEXT("\n\nWARNING: these use its assets and will lose them:") + ListOf(Plan.UsedBy);
	}
	return Ask(Message);
}

int32 AEWDelete::DeletePackages(const TArray<FString>& Packages, TArray<FString>& OutLeft)
{
	OutLeft.Reset();
	if (Packages.Num() == 0)
	{
		return 0;
	}
	FScopedSlowTask Progress(2.f, LOCTEXT("Deleting", "Deleting assets..."));
	Progress.MakeDialog();
	Progress.EnterProgressFrame(1.f);
	TArray<UObject*> Objects;
	for (const FString& Package : Packages)
	{
		TArray<FAssetData> Assets;
		DeleteRegistry().GetAssetsByPackageName(FName(*Package), Assets);
		for (const FAssetData& Asset : Assets)
		{
			if (UObject* Object = LoadForDelete(Asset))
			{
				Objects.AddUnique(Object);
			}
		}
	}
	Progress.EnterProgressFrame(1.f);
	if (Objects.Num() > 0)
	{
		ObjectTools::ForceDeleteObjects(Objects, false);
	}
	for (const FString& Package : Packages)
	{
		if (FPackageName::DoesPackageExist(Package))
		{
			OutLeft.Add(Package);
		}
	}
	return Packages.Num() - OutLeft.Num();
}

bool AEWDelete::Run(const FAEWDeletePlan& Plan, TArray<FString>& Log)
{
	TArray<UPackage*> ToSave;
	TArray<UObject*> Tables;
	for (const TPair<UDataTable*, FName>& Row : Plan.Rows)
	{
		Row.Key->Modify();
		if (!FDataTableEditorUtils::RemoveRow(Row.Key, Row.Value))
		{
			Log.Add(FString::Printf(TEXT("ERROR: %s: could not remove row %s, nothing else was deleted"), *Row.Key->GetName(), *Row.Value.ToString()));
			return false;
		}
		Log.Add(FString::Printf(TEXT("%s: removed row %s"), *Row.Key->GetName(), *Row.Value.ToString()));
		AEWOwnership::ClearOwner(Row.Key->GetPathName(), Row.Value, false);
		Row.Key->MarkPackageDirty();
		Tables.AddUnique(Row.Key);
		ToSave.AddUnique(Row.Key->GetOutermost());
	}
	if (Plan.Rows.Num() > 0)
	{
		for (UDataTable* Composite : Plan.Composites)
		{
			if (Composite)
			{
				AEWTables::RefreshComposite(Composite);
				Tables.AddUnique(Composite);
				ToSave.AddUnique(Composite->GetOutermost());
			}
		}
		AEWOwnership::Save();
		AEWPackaging::LabelSharedTables(Tables, ToSave, &Log);
		if (!UEditorLoadingAndSavingUtils::SavePackages(ToSave, false))
		{
			Log.Add(TEXT("warning: some tables couldn't be saved. Save them from the Content Browser."));
		}
	}

	TArray<FString> Left;
	const int32 Deleted = DeletePackages(Plan.Packages, Left);
	Log.Add(FString::Printf(TEXT("deleted %d of %d assets"), Deleted, Plan.Packages.Num()));
	CleanKeptLabel(Plan.KeptLabel, Plan.Packages);
	if (Left.Num() > 0)
	{
		Log.Add(TEXT("ERROR: the rows are gone, but these assets are still there. Delete them in the Content Browser:") + ListOf(Left, 30));
		return false;
	}
	RemoveDeletedFolder(Plan.Folder, Log);
	return true;
}

#undef LOCTEXT_NAMESPACE
