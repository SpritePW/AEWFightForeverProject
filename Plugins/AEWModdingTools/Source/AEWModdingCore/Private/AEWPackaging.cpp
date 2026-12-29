#include "AEWPackaging.h"
#include "AEWDummies.h"
#include "AEWModdingSettings.h"
#include "AEWOwnership.h"
#include "AEWTableUtils.h"

#include "AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Engine/CompositeDataTable.h"
#include "Engine/DataTable.h"
#include "Engine/PrimaryAssetLabel.h"
#include "IAssetTools.h"
#include "Misc/PackageName.h"
#include "Settings/ProjectPackagingSettings.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "ObjectTools.h"
#include "Misc/Paths.h"
#include "Commandlets/ChunkDependencyInfo.h"

namespace AEWPackaging
{
	static void AddLog(TArray<FString>* Log, const FString& Line)
	{
		if (Log)
		{
			Log->Add(Line);
		}
	}

	static FString NameList(TArray<FString> Names, int32 Max = 30)
	{
		Names.Sort();
		TArray<FString> Lines;
		for (int32 i = 0; i < Names.Num() && i < Max; ++i)
		{
			Lines.Add(TEXT("    ") + Names[i]);
		}
		if (Names.Num() > Max)
		{
			Lines.Add(FString::Printf(TEXT("    ... and %d more"), Names.Num() - Max));
		}
		return FString::Join(Lines, TEXT("\n"));
	}

	static TArray<FString> ObjectNames(const TArray<UObject*>& Objects)
	{
		TArray<FString> Names;
		for (UObject* Object : Objects)
		{
			if (Object)
			{
				Names.Add(Object->GetName());
			}
		}
		return Names;
	}

	static void AddSection(TArray<FString>& Log, const FString& Header, const TArray<FString>& Names)
	{
		if (Names.Num() == 0)
		{
			return;
		}
		Log.Add(TEXT(""));
		Log.Add(Header);
		Log.Add(NameList(Names));
	}

	using AEWPaths::IsUnder;
	using AEWPaths::NormDir;

	const UAEWModdingSettings* Settings()
	{
		return GetDefault<UAEWModdingSettings>();
	}

	int32 EssentialsChunk()
	{
		return Settings()->EssentialsChunkId;
	}

	FString EssentialsPak()
	{
		FString Name = CleanModName(Settings()->EssentialsName);
		if (Name.IsEmpty())
		{
			Name = TEXT("Essentials");
		}
		return Name.EndsWith(TEXT("_P")) ? Name : Name + TEXT("_P");
	}

	bool IsEssentialLabel(const FString& LabelPackage)
	{
		const FString Package = NormDir(LabelPackage);
		return Settings()->EssentialLabels.ContainsByPredicate([&Package](const FSoftObjectPath& Path)
		{
			return Path.GetLongPackageName() == Package;
		});
	}

	static const int32 EssentialPriority = 20;
	static const int32 ModPriority = 10;
	static const int32 UncookedPriority = 0;

	bool MatchCookPriority(UPrimaryAssetLabel* Label)
	{
		const FString Package = Label ? Label->GetOutermost()->GetName() : FString();
		if (!Label || Package == FPackageName::ObjectPathToPackageName(Settings()->DataTablesLabel))
		{
			return false;
		}
		const bool bUncooked = Label->Rules.CookRule == EPrimaryAssetCookRule::NeverCook || Label->Rules.CookRule == EPrimaryAssetCookRule::DevelopmentCook;
		const bool bFixedEssential = !Label->Rules.bApplyRecursively && IsEssentialLabel(Package);
		int32 Want = Label->Rules.Priority;
		if (bUncooked && !bFixedEssential)
		{
			Want = UncookedPriority;
		}
		else if (Want == UncookedPriority)
		{
			Want = bFixedEssential ? EssentialPriority : ModPriority;
		}
		if (Label->Rules.Priority == Want)
		{
			return false;
		}
		Label->Rules.Priority = Want;
		return true;
	}

	void SetLabelCooked(UPrimaryAssetLabel* Label, bool bCook)
	{
		Label->Rules.CookRule = bCook ? EPrimaryAssetCookRule::AlwaysCook : EPrimaryAssetCookRule::DevelopmentCook;
		MatchCookPriority(Label);
	}

	void AddToEssentials(const FString& LabelPackage, const TArray<UObject*>& Assets, TArray<UPackage*>& ToSave, TArray<FString>* Log)
	{
		UPrimaryAssetLabel* Label = UpdateLabel(LabelPackage, EssentialsChunk(), Assets, false, false, ToSave, Log);
		if (!Label)
		{
			return;
		}
		Label->Rules.Priority = EssentialPriority;
		if (IsEssentialLabel(LabelPackage))
		{
			return;
		}
		UAEWModdingSettings* Config = GetMutableDefault<UAEWModdingSettings>();
		const FString Package = NormDir(LabelPackage);
		Config->EssentialLabels.Add(FSoftObjectPath(Package + TEXT(".") + FPackageName::GetShortName(Package)));
		Config->SaveConfig();
		Config->UpdateDefaultConfigFile();
	}

	void ApplyEssentialLabels(TArray<UPackage*>& ToSave, TArray<FString>* Log)
	{
		const int32 Chunk = EssentialsChunk();
		for (const FSoftObjectPath& Path : Settings()->EssentialLabels)
		{
			const FString Package = Path.GetLongPackageName();
			if (Package.IsEmpty() || !FPackageName::DoesPackageExist(Package))
			{
				continue;
			}
			UPrimaryAssetLabel* Label = Cast<UPrimaryAssetLabel>(Path.TryLoad());
			if (!Label)
			{
				AddLog(Log, TEXT("warning: Essential Mods: not a label: ") + Path.ToString());
				continue;
			}
			if (Label->Rules.ChunkId != Chunk)
			{
				AddLog(Log, FString::Printf(TEXT("%s: chunk %d -> %d (%s)"), *Label->GetName(), Label->Rules.ChunkId, Chunk, *EssentialsPak()));
				Label->Modify();
				Label->Rules.ChunkId = Chunk;
				Label->MarkPackageDirty();
				ToSave.AddUnique(Label->GetOutermost());
			}
			if (!Label->Rules.bApplyRecursively && Label->Rules.Priority < EssentialPriority)
			{
				Label->Modify();
				Label->Rules.Priority = EssentialPriority;
				Label->MarkPackageDirty();
				ToSave.AddUnique(Label->GetOutermost());
			}
		}
	}

	template <typename FuncType>
	static void ForEachLabel(FuncType Fn)
	{
		TArray<FAssetData> Labels;
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get().GetAssetsByClass(UPrimaryAssetLabel::StaticClass()->GetFName(), Labels, true);
		for (const FAssetData& Asset : Labels)
		{
			if (UPrimaryAssetLabel* Label = Cast<UPrimaryAssetLabel>(Asset.GetAsset()))
			{
				Fn(*Label, Asset.PackageName.ToString());
			}
		}
	}

	FSimpleMulticastDelegate& OnChunksChanged()
	{
		static FSimpleMulticastDelegate Delegate;
		return Delegate;
	}

	bool IsReservedChunk(int32 ChunkId)
	{
		return ChunkId < FirstModChunk || ChunkId == EssentialsChunk();
	}

	static void ChunkMoved(const UPrimaryAssetLabel* Label, int32 From, int32 To, TArray<FString>* Log)
	{
		if (From > 0)
		{
			AddLog(Log, FString::Printf(TEXT("%s: chunk %d -> %d"), *Label->GetName(), From, To));
		}
		if (!IsReservedChunk(From))
		{
			bool bUsed = false;
			ForEachLabel([&bUsed, Label, From](const UPrimaryAssetLabel& Other, const FString&) { bUsed |= &Other != Label && Other.Rules.ChunkId == From; });
			UAEWModdingSettings* Config = GetMutableDefault<UAEWModdingSettings>();
			const int32 Old = Config->ChunkOutputs.IndexOfByPredicate([From](const FAEWChunkOutput& Out) { return Out.ChunkId == From; });
			if (!bUsed && Old != INDEX_NONE)
			{
				if (IsReservedChunk(To) || Config->ChunkOutputs.ContainsByPredicate([To](const FAEWChunkOutput& Out) { return Out.ChunkId == To; }))
				{
					Config->ChunkOutputs.RemoveAt(Old);
				}
				else
				{
					Config->ChunkOutputs[Old].ChunkId = To;
				}
				Config->SaveConfig();
				Config->UpdateDefaultConfigFile();
			}
		}
		OnChunksChanged().Broadcast();
	}

	void GetModsByChunk(TMap<int32, TArray<FString>>& Out, const FString& ExceptLabel)
	{
		ForEachLabel([&Out, &ExceptLabel](const UPrimaryAssetLabel& Label, const FString& Package)
		{
			if (!IsReservedChunk(Label.Rules.ChunkId) && Package != ExceptLabel)
			{
				Out.FindOrAdd(Label.Rules.ChunkId).AddUnique(AEWOwnership::ModName(Package));
			}
		});
		Out.KeySort(TLess<int32>());
	}

	int32 ResolveChunk(const FString& LabelPackage, int32 Wanted, TArray<FString>* Log)
	{
		if (!LabelPackage.IsEmpty() && IsEssentialLabel(LabelPackage))
		{
			return EssentialsChunk();
		}
		if (Wanted > 0 && !IsReservedChunk(Wanted))
		{
			return Wanted;
		}
		const int32 Chunk = ChunkForLabel(LabelPackage);
		if (Wanted > 0)
		{
			AddLog(Log, FString::Printf(TEXT("warning: chunk %d is reserved, used %d."), Wanted, Chunk));
		}
		return Chunk;
	}

	FText DescribeChunk(const FString& LabelPackage, int32 Wanted)
	{
		if (!LabelPackage.IsEmpty() && IsEssentialLabel(LabelPackage))
		{
			return FText::FromString(FString::Printf(TEXT("In %s (chunk %d)."), *EssentialsPak(), EssentialsChunk()));
		}
		if (Wanted > 0 && IsReservedChunk(Wanted))
		{
			return FText::FromString(FString::Printf(TEXT("%d is reserved. Use %d or higher."), Wanted, FirstModChunk));
		}
		const int32 Chunk = ResolveChunk(LabelPackage, Wanted);
		TMap<int32, TArray<FString>> Mods;
		GetModsByChunk(Mods, LabelPackage);
		FString Text = FString::Printf(TEXT("Chunk %d"), Chunk);
		if (const TArray<FString>* Others = Mods.Find(Chunk))
		{
			Text += TEXT(", packed with ") + FString::Join(*Others, TEXT(", "));
		}
		else
		{
			Text += TEXT(", on its own");
		}
		const FAEWChunkOutput* Output = Settings()->ChunkOutputs.FindByPredicate([Chunk](const FAEWChunkOutput& Out) { return Out.ChunkId == Chunk; });
		if (Output && !Output->Name.IsEmpty())
		{
			Text += FString::Printf(TEXT(" (pak: %s)"), *CleanModName(Output->Name));
		}
		return FText::FromString(Text + TEXT("."));
	}

	UPrimaryAssetLabel* FindLabelAsset(const FString& LabelPackage)
	{
		const FString Package = NormDir(LabelPackage);
		return !LabelPackage.IsEmpty() && FPackageName::IsValidLongPackageName(Package) && FPackageName::DoesPackageExist(Package)
			? LoadObject<UPrimaryAssetLabel>(nullptr, *(Package + TEXT(".") + FPackageName::GetShortName(Package)), nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	}

	bool SetLabelChunk(UPrimaryAssetLabel* Label, int32 ChunkId, TArray<FString>* Log)
	{
		if (!Label || IsReservedChunk(ChunkId) || Label->Rules.ChunkId == ChunkId)
		{
			return false;
		}
		const int32 Old = Label->Rules.ChunkId;
		Label->Modify();
		Label->Rules.ChunkId = ChunkId;
		Label->MarkPackageDirty();
		UEditorLoadingAndSavingUtils::SavePackages({ Label->GetOutermost() }, false);
		ChunkMoved(Label, Old, ChunkId, Log);
		return true;
	}

	int32 NextFreeChunkId()
	{
		const UAEWModdingSettings* S = Settings();
		TSet<int32> Used;
		Used.Add(EssentialsChunk());
		IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		TArray<FAssetData> Labels;
		AR.GetAssetsByClass(UPrimaryAssetLabel::StaticClass()->GetFName(), Labels, true);
		for (const FAssetData& A : Labels)
		{
			if (UPrimaryAssetLabel* L = Cast<UPrimaryAssetLabel>(A.GetAsset()))
			{
				if (L->Rules.ChunkId > 0)
				{
					Used.Add(L->Rules.ChunkId);
				}
			}
		}
		int32 Id = FMath::Max(FirstModChunk, S->ChunkId);
		while (Used.Contains(Id))
		{
			++Id;
		}
		return Id;
	}

	int32 ChunkForLabel(const FString& LabelPackage)
	{
		const FString PackageName = NormDir(LabelPackage);
		const FString Name = FPackageName::GetShortName(PackageName);
		if (LabelPackage.IsEmpty() || !FPackageName::IsValidLongPackageName(PackageName))
		{
			return NextFreeChunkId();
		}
		if (UPrimaryAssetLabel* L = LoadObject<UPrimaryAssetLabel>(nullptr, *(PackageName + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			if (L->Rules.ChunkId > 0)
			{
				return L->Rules.ChunkId;
			}
		}
		return NextFreeChunkId();
	}

	UPrimaryAssetLabel* UpdateLabel(const FString& LabelPackage, int32 ChunkId, const TArray<UObject*>& Assets,
		bool bLabelDirectory, bool bRecursive, TArray<UPackage*>& ToSave, TArray<FString>* Log)
	{
		const FString PackageName = NormDir(LabelPackage);
		const FString Folder = FPackageName::GetLongPackagePath(PackageName);
		const FString Name = FPackageName::GetShortName(PackageName);
		if (!FPackageName::IsValidLongPackageName(PackageName))
		{
			AddLog(Log, TEXT("warning: invalid label path ") + PackageName);
			return nullptr;
		}

		UPrimaryAssetLabel* Label = LoadObject<UPrimaryAssetLabel>(nullptr, *(PackageName + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		const bool bNew = Label == nullptr;
		if (!Label)
		{
			IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
			Label = Cast<UPrimaryAssetLabel>(AssetTools.CreateAsset(Name, Folder, UPrimaryAssetLabel::StaticClass(), nullptr));
		}
		if (!Label)
		{
			AddLog(Log, TEXT("warning: could not create ") + PackageName);
			return nullptr;
		}

		Label->Modify();
		const int32 OldChunk = Label->Rules.ChunkId;
		Label->Rules.ChunkId = ChunkId;
		if (OldChunk != ChunkId)
		{
			ChunkMoved(Label, OldChunk, ChunkId, Log);
		}
		if (bNew || Label->Rules.CookRule == EPrimaryAssetCookRule::Unknown)
		{
			Label->Rules.CookRule = EPrimaryAssetCookRule::AlwaysCook;
		}
		Label->Rules.bApplyRecursively = bRecursive;
		Label->Rules.Priority = ModPriority;
		MatchCookPriority(Label);
		Label->bLabelAssetsInMyDirectory = bLabelDirectory;
		int32 Added = 0;
		for (UObject* Object : Assets)
		{
			if (!Object)
			{
				continue;
			}
			const TSoftObjectPtr<UObject> Soft(Object);
			if (!Label->ExplicitAssets.Contains(Soft))
			{
				Label->ExplicitAssets.Add(Soft);
				++Added;
			}
		}
		Label->MarkPackageDirty();
		ToSave.AddUnique(Label->GetOutermost());
		if (bNew || Added > 0)
		{
			AddLog(Log, FString::Printf(TEXT("%s%s (chunk %d): %d asset(s) added%s"), *Name, bNew ? TEXT(" [new]") : TEXT(""), ChunkId, Added,
				bLabelDirectory ? (bRecursive ? TEXT(", plus its folder and sub-folders") : TEXT(", plus its folder")) : TEXT("")));
		}

		TArray<FString> Opened;
		AllowCooking(PackageName, &Opened);
		AllowCookingOf(Assets, &Opened);
		for (const FString& Dir : Opened)
		{
			AddLog(Log, TEXT("Now cookable (removed from 'Directories to never cook'): ") + Dir);
		}
		return Label;
	}

	static bool IsNewTable(const UObject* Object)
	{
		if (!Object || !Object->IsA<UDataTable>() || Object->IsA<UCompositeDataTable>())
		{
			return false;
		}
		const FString Path = Object->GetOutermost()->GetName();
		return Object->GetName().EndsWith(TEXT("_New")) || Path.Contains(TEXT("/New/"));
	}

	static void CollectWithParents(UObject* Object, TArray<UObject*>& All)
	{
		if (!Object || All.Contains(Object))
		{
			return;
		}
		All.Add(Object);
		if (UDataTable* Table = Cast<UDataTable>(Object))
		{
			for (UDataTable* Parent : AEWTables::GetParents(Table))
			{
				CollectWithParents(Parent, All);
			}
		}
	}

	static bool IsUnchangedComposite(UDataTable* Table)
	{
		if (!Cast<UCompositeDataTable>(Table))
		{
			return false;
		}
		bool bHasNew = false;
		for (UDataTable* Parent : AEWTables::GetParents(Table))
		{
			if (IsNewTable(Parent))
			{
				bHasNew = true;
				if (Parent->GetRowMap().Num() > 0)
				{
					return false;
				}
			}
		}
		return bHasNew;
	}

	static TArray<UObject*> PruneUnchangedTables(TArray<UObject*>& All, TArray<FString>* Log)
	{
		TArray<UObject*> Dropped;
		TSet<UObject*> Drop;
		TSet<UObject*> Keep;
		for (UObject* Object : All)
		{
			UDataTable* Table = Cast<UDataTable>(Object);
			if (!Cast<UCompositeDataTable>(Table))
			{
				continue;
			}
			const bool bUnchanged = IsUnchangedComposite(Table);
			(bUnchanged ? Drop : Keep).Add(Table);
			for (UDataTable* Parent : AEWTables::GetParents(Table))
			{
				(bUnchanged ? Drop : Keep).Add(Parent);
			}
		}
		for (UObject* Object : All)
		{
			if (IsNewTable(Object) && CastChecked<UDataTable>(Object)->GetRowMap().Num() == 0 && !Keep.Contains(Object))
			{
				Drop.Add(Object);
			}
		}
		for (int32 i = All.Num() - 1; i >= 0; --i)
		{
			if (Drop.Contains(All[i]) && !Keep.Contains(All[i]))
			{
				Dropped.Add(All[i]);
				All.RemoveAt(i);
			}
		}
		if (Log && Dropped.Num() > 0)
		{
			AddSection(*Log, FString::Printf(TEXT("Not labelled, no new rows (%d):"), Dropped.Num()), ObjectNames(Dropped));
		}
		return Dropped;
	}

	static void RemoveFromLabel(const FString& LabelPackage, const TArray<UObject*>& Objects, TArray<UPackage*>& ToSave)
	{
		if (LabelPackage.IsEmpty() || Objects.Num() == 0)
		{
			return;
		}
		const FString Package = NormDir(LabelPackage);
		UPrimaryAssetLabel* Label = LoadObject<UPrimaryAssetLabel>(nullptr, *(Package + TEXT(".") + FPackageName::GetShortName(Package)), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Label)
		{
			return;
		}
		const int32 Removed = Label->ExplicitAssets.RemoveAll([&Objects](const TSoftObjectPtr<UObject>& Soft)
		{
			return Objects.ContainsByPredicate([&Soft](UObject* O) { return Soft.ToSoftObjectPath() == FSoftObjectPath(O); });
		});
		if (Removed > 0)
		{
			Label->Modify();
			Label->MarkPackageDirty();
			ToSave.AddUnique(Label->GetOutermost());
		}
	}

	bool MergeOldTableLabels(TArray<FString>* Log)
	{
		const FString Target = NormDir(Settings()->DataTablesLabel);
		if (Target.IsEmpty())
		{
			return false;
		}
		IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		TArray<FAssetData> Old;
		AR.GetAssetsByClass(UPrimaryAssetLabel::StaticClass()->GetFName(), Old, true);
		Old.RemoveAll([&Target](const FAssetData& A)
		{
			const bool bOldName = A.AssetName == TEXT("PAL_AEWBaseTables") || A.AssetName == TEXT("PAL_AEWNewTables")
				|| A.AssetName == TEXT("PAL_AEWEssentials");
			return !bOldName || A.PackageName.ToString() == Target;
		});
		if (Old.Num() == 0)
		{
			return false;
		}

		TArray<UObject*> Assets;
		bool bCooked = false;
		for (const FAssetData& A : Old)
		{
			UPrimaryAssetLabel* OldLabel = Cast<UPrimaryAssetLabel>(A.GetAsset());
			if (!OldLabel)
			{
				AddLog(Log, TEXT("warning: could not load ") + A.PackageName.ToString() + TEXT("; the old table labels are kept."));
				return false;
			}
			bCooked = bCooked || OldLabel->Rules.CookRule == EPrimaryAssetCookRule::AlwaysCook;
			for (const TSoftObjectPtr<UObject>& Soft : OldLabel->ExplicitAssets)
			{
				if (UObject* Object = Soft.LoadSynchronous())
				{
					Assets.AddUnique(Object);
				}
			}
		}

		const bool bNew = !FPackageName::DoesPackageExist(Target);
		TArray<UPackage*> ToSave;
		UPrimaryAssetLabel* Label = UpdateLabel(Target, EssentialsChunk(), Assets, false, false, ToSave, Log);
		if (!Label)
		{
			return false;
		}
		if (bNew && !bCooked)
		{
			Label->Rules.CookRule = EPrimaryAssetCookRule::DevelopmentCook;
		}
		if (!UEditorLoadingAndSavingUtils::SavePackages(ToSave, false) || !FPackageName::DoesPackageExist(Target))
		{
			AddLog(Log, TEXT("warning: could not save ") + Target + TEXT("; the old table labels are kept."));
			return false;
		}

		ObjectTools::DeleteAssets(Old, false);
		TArray<UPackage*> Left;
		for (const FAssetData& A : Old)
		{
			const FString Name = A.PackageName.ToString();
			if (!FPackageName::DoesPackageExist(Name))
			{
				AddLog(Log, FString::Printf(TEXT("%s moved into %s and deleted."), *A.AssetName.ToString(), *Label->GetName()));
				continue;
			}
			AddLog(Log, TEXT("warning: could not delete ") + Name + TEXT(". It is empty and not cooked now; delete it by hand."));
			if (UPrimaryAssetLabel* OldLabel = LoadObject<UPrimaryAssetLabel>(nullptr, *(Name + TEXT(".") + A.AssetName.ToString()), nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				OldLabel->Modify();
				OldLabel->ExplicitAssets.Empty();
				OldLabel->Rules.CookRule = EPrimaryAssetCookRule::DevelopmentCook;
				OldLabel->MarkPackageDirty();
				Left.Add(OldLabel->GetOutermost());
			}
		}
		if (Left.Num() > 0)
		{
			UEditorLoadingAndSavingUtils::SavePackages(Left, false);
		}
		return true;
	}

	UPrimaryAssetLabel* LabelSharedTables(const TArray<UObject*>& Objects, TArray<UPackage*>& ToSave, TArray<FString>* Log)
	{
		const UAEWModdingSettings* S = Settings();
		TArray<UObject*> All;
		for (UObject* Object : Objects)
		{
			CollectWithParents(Object, All);
		}
		const TArray<UObject*> Dropped = PruneUnchangedTables(All, Log);
		RemoveFromLabel(S->DataTablesLabel, Dropped, ToSave);
		if (All.Num() == 0 || S->DataTablesLabel.IsEmpty())
		{
			return nullptr;
		}
		return UpdateLabel(S->DataTablesLabel, EssentialsChunk(), All, false, false, ToSave, Log);
	}

	static void ReplaceTableEntries(const FString& LabelPackage, int32 ChunkId, const TArray<UObject*>& Tables, TArray<UPackage*>& ToSave, TArray<FString>* Log, TArray<FString>* Cookable)
	{
		if (LabelPackage.IsEmpty())
		{
			return;
		}
		UPrimaryAssetLabel* Label = UpdateLabel(LabelPackage, ChunkId, {}, false, false, ToSave, Log);
		if (!Label)
		{
			return;
		}
		const int32 Before = Label->ExplicitAssets.Num();
		Label->ExplicitAssets.RemoveAll([](const TSoftObjectPtr<UObject>& Soft)
		{
			UObject* Object = Soft.Get();
			if (!Object)
			{
				Object = Soft.LoadSynchronous();
			}
			return Object == nullptr || Object->IsA<UDataTable>();
		});
		for (UObject* Table : Tables)
		{
			Label->ExplicitAssets.AddUnique(TSoftObjectPtr<UObject>(Table));
		}
		Label->MarkPackageDirty();
		if (Log)
		{
			const int32 Diff = Tables.Num() - Before;
			AddSection(*Log, FString::Printf(TEXT("%s, chunk %d: %d table(s)%s"), *Label->GetName(), ChunkId, Tables.Num(),
				Diff == 0 ? TEXT("") : *FString::Printf(TEXT(" (%+d)"), Diff)), ObjectNames(Tables));
			if (Tables.Num() == 0)
			{
				Log->Add(TEXT(""));
				Log->Add(FString::Printf(TEXT("%s, chunk %d: empty"), *Label->GetName(), ChunkId));
			}
		}
		AllowCookingOf(Tables, Cookable);
	}

	static TArray<UDataTable*> AllTables()
	{
		const UAEWModdingSettings* S = Settings();
		IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		TArray<FAssetData> Assets;
		for (const FDirectoryPath& Folder : S->TableFolders)
		{
			const FString Dir = NormDir(Folder.Path);
			if (!Dir.IsEmpty())
			{
				AR.GetAssetsByPath(FName(*Dir), Assets, true);
			}
		}

		TArray<UDataTable*> Tables;
		for (const FAssetData& Asset : Assets)
		{
			if (Asset.AssetClass == UDataTable::StaticClass()->GetFName() || Asset.AssetClass == UCompositeDataTable::StaticClass()->GetFName())
			{
				if (UDataTable* Table = Cast<UDataTable>(Asset.GetAsset()))
				{
					Tables.AddUnique(Table);
				}
			}
		}
		return Tables;
	}

	static bool IsSoundLink(const FObjectProperty* Property)
	{
		for (const UClass* Class = Property->PropertyClass; Class; Class = Class->GetSuperClass())
		{
			if (Class->GetName().Contains(TEXT("Sound")))
			{
				return true;
			}
		}
		return Property->GetName().Contains(TEXT("Cue"));
	}

	static void CountSoundLinks(const FProperty* Property, const uint8* Value, int32& Set, int32& Empty);

	static void CountSoundLinks(const UStruct* Struct, const uint8* Data, int32& Set, int32& Empty)
	{
		for (TFieldIterator<FProperty> It(Struct); It; ++It)
		{
			for (int32 i = 0; i < It->ArrayDim; ++i)
			{
				CountSoundLinks(*It, It->ContainerPtrToValuePtr<uint8>(Data, i), Set, Empty);
			}
		}
	}

	static void CountSoundLinks(const FProperty* Property, const uint8* Value, int32& Set, int32& Empty)
	{
		if (const FObjectProperty* Object = CastField<FObjectProperty>(Property))
		{
			if (IsSoundLink(Object))
			{
				++(Object->GetObjectPropertyValue(Value) ? Set : Empty);
			}
		}
		else if (const FStructProperty* Inner = CastField<FStructProperty>(Property))
		{
			CountSoundLinks(Inner->Struct, Value, Set, Empty);
		}
		else if (const FArrayProperty* Array = CastField<FArrayProperty>(Property))
		{
			FScriptArrayHelper Helper(Array, Value);
			for (int32 i = 0; i < Helper.Num(); ++i)
			{
				CountSoundLinks(Array->Inner, Helper.GetRawPtr(i), Set, Empty);
			}
		}
	}

	static bool HasLostSounds(const UDataTable* Table)
	{
		int32 Set = 0;
		int32 Empty = 0;
		if (const UScriptStruct* Struct = Table->GetRowStruct())
		{
			for (const TPair<FName, uint8*>& Row : Table->GetRowMap())
			{
				CountSoundLinks(Struct, Row.Value, Set, Empty);
			}
		}
		return Set == 0 && Empty > 0;
	}

	void GetExtendedTables(TArray<UDataTable*>& Out, TArray<FString>* Log)
	{
		const TArray<UDataTable*> Tables = AllTables();
		TArray<UObject*> Lost;
		TArray<FString> LostNames;
		for (UDataTable* Table : Tables)
		{
			const TArray<UDataTable*> Parents = Cast<UCompositeDataTable>(Table) ? AEWTables::GetParents(Table) : TArray<UDataTable*>();
			if (Parents.ContainsByPredicate([](UDataTable* P) { return P && !IsNewTable(P) && HasLostSounds(P); }))
			{
				LostNames.Add(Table->GetName());
				CollectWithParents(Table, Lost);
			}
		}
		int32 Plain = 0;
		for (UDataTable* Table : Tables)
		{
			const bool bExtended = Cast<UCompositeDataTable>(Table) && AEWTables::GetParents(Table).ContainsByPredicate([](UDataTable* P) { return IsNewTable(P); });
			if ((bExtended || IsNewTable(Table)) && !Lost.Contains(Table))
			{
				Out.AddUnique(Table);
			}
			else if (!Cast<UCompositeDataTable>(Table) && !IsNewTable(Table) && !Table->GetOutermost()->GetName().Contains(TEXT("/Original/")))
			{
				++Plain;
			}
		}
		if (Log && LostNames.Num() > 0)
		{
			Log->Add(FString::Printf(TEXT("Left out, their sound links are missing in this project, so the game keeps its own table: %d. Fix Broken Table Links puts them back."), LostNames.Num()));
			Log->Add(NameList(LostNames, 100));
		}
		AddLog(Log, FString::Printf(TEXT("%d table(s) without a _New table are not packaged either."), Plain));
	}

	int32 RebuildTableLabels(TArray<FString>& Log, ETableLabels Mode, const TArray<UDataTable*>* OnlyTables)
	{
		const bool bOnlyNewWithRows = Mode == ETableLabels::ModRows;
		const UAEWModdingSettings* S = Settings();
		TArray<UDataTable*> Tables = AllTables();

		TArray<UObject*> All;
		if (Mode == ETableLabels::All && OnlyTables)
		{
			for (UDataTable* Table : *OnlyTables)
			{
				CollectWithParents(Table, All);
			}
		}
		for (UDataTable* Table : (Mode == ETableLabels::All && OnlyTables) ? TArray<UDataTable*>() : Tables)
		{
			if (bOnlyNewWithRows)
			{
				if (IsNewTable(Table) && Table->GetRowMap().Num() > 0)
				{
					All.AddUnique(Table);
				}
			}
			else if (IsNewTable(Table))
			{
				All.AddUnique(Table);
			}
			else if (Cast<UCompositeDataTable>(Table) && AEWTables::GetParents(Table).ContainsByPredicate([](UDataTable* P) { return IsNewTable(P); }))
			{
				CollectWithParents(Table, All);
			}
		}

		for (const FSoftObjectPath& Path : Mode == ETableLabels::All ? TArray<FSoftObjectPath>() : S->AlwaysLabelTables)
		{
			if (UDataTable* Table = Cast<UDataTable>(Path.TryLoad()))
			{
				All.AddUnique(Table);
			}
		}

		TArray<FString> Body;
		TArray<FString> Cookable;
		if (Mode == ETableLabels::Changed)
		{
			PruneUnchangedTables(All, &Body);
		}
		TArray<FString> Skipped = Body;
		Body.Reset();
		TArray<UPackage*> ToSave;
		ReplaceTableEntries(S->DataTablesLabel, EssentialsChunk(), All, ToSave, &Body, &Cookable);
		ApplyEssentialLabels(ToSave, &Body);
		UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);

		Log.Add(FString::Printf(TEXT("Data tables label rebuilt%s: %d of %d table(s) labelled."), bOnlyNewWithRows ? TEXT(" (only _New tables with rows)") : (Mode == ETableLabels::All ? TEXT(" (all, for Essentials)") : TEXT("")),
			All.Num(), Tables.Num()));
		Log.Append(Body);
		Log.Append(Skipped);
		AddSection(Log, TEXT("Removed from 'Directories to never cook':"), Cookable);
		return All.Num();
	}

	bool AllowCooking(const FString& PackageName, TArray<FString>* Log)
	{
		UProjectPackagingSettings* PS = GetMutableDefault<UProjectPackagingSettings>();
		IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		const FString Folder = FPackageName::GetLongPackagePath(PackageName);
		bool bChanged = false;

		auto AddNever = [PS](const FString& Dir)
		{
			if (!PS->DirectoriesToNeverCook.ContainsByPredicate([&Dir](const FDirectoryPath& D) { return NormDir(D.Path) == Dir; }))
			{
				FDirectoryPath Path;
				Path.Path = Dir;
				PS->DirectoriesToNeverCook.Add(Path);
			}
		};

		for (int32 Guard = 0; Guard < 64; ++Guard)
		{
			const int32 Index = PS->DirectoriesToNeverCook.IndexOfByPredicate([&Folder](const FDirectoryPath& D) { return IsUnder(Folder, NormDir(D.Path)); });
			if (Index == INDEX_NONE)
			{
				break;
			}
			FString Current = NormDir(PS->DirectoriesToNeverCook[Index].Path);
			PS->DirectoriesToNeverCook.RemoveAt(Index);
			bChanged = true;
			while (true)
			{
				FString Next;
				if (Current != Folder)
				{
					const FString Rest = Folder.Mid(Current.Len() + 1);
					FString First, Tail;
					Next = Rest.Split(TEXT("/"), &First, &Tail) ? Current + TEXT("/") + First : Current + TEXT("/") + Rest;
				}
				TArray<FString> Subs;
				AR.GetSubPaths(Current, Subs, false);
				for (const FString& Sub : Subs)
				{
					const FString Dir = NormDir(Sub);
					if (Dir != Next)
					{
						AddNever(Dir);
					}
				}
				if (Current == Folder)
				{
					break;
				}
				Current = Next;
			}
		}

		if (bChanged)
		{
			PS->SaveConfig();
			PS->UpdateDefaultConfigFile();
			AddLog(Log, Folder);
		}
		return bChanged;
	}

	struct FKeptPath
	{
		FString Path;
		bool bRecursive = false;
	};

	static bool IsCookedGamePackage(const FString& PackageName)
	{
		if (AEWDummies::IsDummy(PackageName))
		{
			return true;
		}
		FString File;
		if (!FPackageName::DoesPackageExist(PackageName, nullptr, &File))
		{
			return true;
		}
		return IFileManager::Get().FileExists(*FPaths::ChangeExtension(File, TEXT(".uexp")));
	}

	int32 CollectLabelledPackages(TArray<FString>& OutPackages)
	{
		IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		TArray<FAssetData> Labels;
		AR.GetAssetsByClass(UPrimaryAssetLabel::StaticClass()->GetFName(), Labels, true);
		TSet<FName> Seen;
		auto Add = [&](FName Package)
		{
			if (!Package.IsNone() && !Seen.Contains(Package))
			{
				Seen.Add(Package);
				OutPackages.Add(Package.ToString());
			}
		};
		int32 Count = 0;
		for (const FAssetData& A : Labels)
		{
			UPrimaryAssetLabel* Label = Cast<UPrimaryAssetLabel>(A.GetAsset());
			if (!Label || Label->Rules.CookRule != EPrimaryAssetCookRule::AlwaysCook)
			{
				continue;
			}
			++Count;
			if (Label->bLabelAssetsInMyDirectory)
			{
				TArray<FAssetData> InDir;
				AR.GetAssetsByPath(FName(*FPackageName::GetLongPackagePath(A.PackageName.ToString())), InDir, true);
				for (const FAssetData& D : InDir)
				{
					if (D.PackageName != A.PackageName && D.AssetClass != UPrimaryAssetLabel::StaticClass()->GetFName())
					{
						Add(D.PackageName);
					}
				}
			}
			for (const TSoftObjectPtr<UObject>& Soft : Label->ExplicitAssets)
			{
				if (!Soft.IsNull())
				{
					Add(FName(*Soft.ToSoftObjectPath().GetLongPackageName()));
				}
			}
		}
		return Count;
	}

	static FString DetachChunksFromChunkZero(const TSet<int32>& InChunks)
	{
		TArray<int32> Chunks = InChunks.Array();
		Chunks.Sort();
		if (Chunks.Num() == 0)
		{
			return FString();
		}
		if (Chunks.Num() == 1)
		{
			Chunks.Add(Chunks[0] + 1);
		}
		UChunkDependencyInfo* Info = GetMutableDefault<UChunkDependencyInfo>();
		auto Key = [](const TArray<FChunkDependency>& Array)
		{
			TArray<FString> Parts;
			for (const FChunkDependency& D : Array)
			{
				Parts.Add(FString::Printf(TEXT("%d>%d"), D.ChunkID, D.ParentChunkID));
			}
			Parts.Sort();
			return FString::Join(Parts, TEXT(","));
		};
		const FString Before = Key(Info->DependencyArray);
		Info->DependencyArray.RemoveAll([&Chunks](const FChunkDependency& D) { return Chunks.Contains(D.ChunkID); });
		for (int32 i = 0; i < Chunks.Num(); ++i)
		{
			FChunkDependency Dep;
			Dep.ChunkID = Chunks[i];
			Dep.ParentChunkID = Chunks[(i + 1) % Chunks.Num()];
			Info->DependencyArray.Add(Dep);
		}
		if (Key(Info->DependencyArray) != Before)
		{
			Info->SaveConfig();
			Info->UpdateDefaultConfigFile();
		}
		TArray<FString> Ids;
		for (int32 Id : Chunks)
		{
			Ids.Add(LexToString(Id));
		}
		return FString::Join(Ids, TEXT(", "));
	}

	int32 CookOnlyLabelledContent(TArray<FString>& Log, int32* OutMissing)
	{
		IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		UProjectPackagingSettings* PS = GetMutableDefault<UProjectPackagingSettings>();
		const FString Root = TEXT("/Game");

		TArray<FKeptPath> Kept;
		TSet<FName> KeptPackages;
		auto KeepPackage = [&](const FString& Package)
		{
			if (IsUnder(Package, Root))
			{
				Kept.Add({ FPackageName::GetLongPackagePath(Package), false });
				KeptPackages.Add(FName(*Package));
			}
		};

		TArray<FAssetData> Labels;
		AR.GetAssetsByClass(UPrimaryAssetLabel::StaticClass()->GetFName(), Labels, true);
		int32 LabelCount = 0;
		TSet<int32> ModChunks;
		TArray<UPackage*> Relaxed;
		TArray<FString> RelaxedNames;
		for (const FAssetData& A : Labels)
		{
			UPrimaryAssetLabel* Label = Cast<UPrimaryAssetLabel>(A.GetAsset());
			if (Label && Label->Rules.CookRule == EPrimaryAssetCookRule::NeverCook)
			{
				Label->Modify();
				Label->Rules.CookRule = EPrimaryAssetCookRule::DevelopmentCook;
				Label->MarkPackageDirty();
				Relaxed.Add(Label->GetOutermost());
				RelaxedNames.Add(A.AssetName.ToString());
			}
			if (Label && A.PackageName.ToString().StartsWith(TEXT("/Game/")) && MatchCookPriority(Label))
			{
				Label->MarkPackageDirty();
				Relaxed.AddUnique(Label->GetOutermost());
			}
		}
		if (Relaxed.Num() > 0)
		{
			UEditorLoadingAndSavingUtils::SavePackages(Relaxed, false);
		}
		if (RelaxedNames.Num() > 0)
		{
			AddSection(Log, TEXT("Unticked labels changed from Never Cook to Development Cook:"), RelaxedNames);
		}
		for (const FAssetData& A : Labels)
		{
			UPrimaryAssetLabel* Label = Cast<UPrimaryAssetLabel>(A.GetAsset());
			if (!Label || Label->Rules.CookRule == EPrimaryAssetCookRule::NeverCook || Label->Rules.CookRule == EPrimaryAssetCookRule::DevelopmentCook)
			{
				continue;
			}
			++LabelCount;
			if (Label->Rules.ChunkId > 0)
			{
				ModChunks.Add(Label->Rules.ChunkId);
			}
			const FString Package = A.PackageName.ToString();
			KeepPackage(Package);
			if (Label->bLabelAssetsInMyDirectory)
			{
				const FString Dir = FPackageName::GetLongPackagePath(Package);
				Kept.Add({ Dir, true });
				TArray<FAssetData> InDir;
				AR.GetAssetsByPath(FName(*Dir), InDir, true);
				for (const FAssetData& D : InDir)
				{
					KeptPackages.Add(D.PackageName);
				}
			}
			for (const TSoftObjectPtr<UObject>& Soft : Label->ExplicitAssets)
			{
				if (!Soft.IsNull())
				{
					KeepPackage(Soft.ToSoftObjectPath().GetLongPackageName());
				}
			}
		}
		for (const FFilePath& Map : PS->MapsToCook)
		{
			KeepPackage(Map.FilePath);
		}
		for (const FDirectoryPath& Dir : PS->DirectoriesToAlwaysCook)
		{
			const FString D = NormDir(Dir.Path);
			if (IsUnder(D, Root))
			{
				Kept.Add({ D, true });
			}
		}

		TArray<FString> Never;
		TFunction<void(const FString&)> Visit = [&](const FString& Dir)
		{
			bool bHasKept = false;
			for (const FKeptPath& K : Kept)
			{
				if (K.bRecursive && IsUnder(Dir, K.Path))
				{
					return;
				}
				if (IsUnder(K.Path, Dir))
				{
					bHasKept = true;
				}
			}
			if (!bHasKept)
			{
				Never.Add(Dir);
				return;
			}
			TArray<FString> Subs;
			AR.GetSubPaths(Dir, Subs, false);
			for (const FString& Sub : Subs)
			{
				Visit(NormDir(Sub));
			}
		};
		Visit(Root);
		Never.Sort();

		TArray<FDirectoryPath> NewList;
		for (const FDirectoryPath& D : PS->DirectoriesToNeverCook)
		{
			if (!IsUnder(NormDir(D.Path), Root))
			{
				NewList.Add(D);
			}
		}
		const FString Sounds = TEXT("/CriWare");
		if (FPackageName::MountPointExists(Sounds + TEXT("/")) && !NewList.ContainsByPredicate([&Sounds](const FDirectoryPath& D) { return NormDir(D.Path) == Sounds; }))
		{
			FDirectoryPath Path;
			Path.Path = Sounds;
			NewList.Add(Path);
		}
		for (const FString& D : Never)
		{
			FDirectoryPath Path;
			Path.Path = D;
			NewList.Add(Path);
		}
		auto ListKey = [](const TArray<FDirectoryPath>& List)
		{
			TArray<FString> Parts;
			for (const FDirectoryPath& D : List)
			{
				Parts.Add(NormDir(D.Path));
			}
			return FString::Join(Parts, TEXT("|"));
		};
		const bool bWasCookAll = PS->bCookAll;
		TArray<FString> LabelDirs;
		for (const FAssetData& A : Labels)
		{
			UPrimaryAssetLabel* Label = Cast<UPrimaryAssetLabel>(A.GetAsset());
			if (Label && Label->bLabelAssetsInMyDirectory && A.PackageName.ToString().StartsWith(TEXT("/Game/")))
			{
				LabelDirs.Add(FPackageName::GetLongPackagePath(A.PackageName.ToString()));
			}
		}
		TArray<FString> DroppedMaps;
		const int32 MapsBefore = PS->MapsToCook.Num();
		PS->MapsToCook.RemoveAll([&LabelDirs, &DroppedMaps](const FFilePath& Map)
		{
			FString Package = Map.FilePath;
			Package.Split(TEXT("."), &Package, nullptr);
			bool bLabelled = false;
			for (const FString& Dir : LabelDirs)
			{
				bLabelled = bLabelled || Package.StartsWith(Dir + TEXT("/"));
			}
			if (bLabelled || (Package.StartsWith(TEXT("/Game/")) && !FPackageName::DoesPackageExist(Package)))
			{
				DroppedMaps.Add(Package);
				return true;
			}
			return false;
		});
		if (DroppedMaps.Num() > 0)
		{
			AddSection(Log, TEXT("Removed from 'List of maps to include':"), DroppedMaps);
		}
		const bool bSettingsChanged = bWasCookAll || PS->bCookMapsOnly || ListKey(PS->DirectoriesToNeverCook) != ListKey(NewList) || PS->MapsToCook.Num() != MapsBefore;
		PS->DirectoriesToNeverCook = NewList;
		PS->bCookAll = false;
		PS->bCookMapsOnly = false;
		if (bSettingsChanged)
		{
			PS->SaveConfig();
			PS->UpdateDefaultConfigFile();
		}

		const FString ChunkLine = DetachChunksFromChunkZero(ModChunks);

		auto IsNever = [&Never](const FString& Package)
		{
			const FString Dir = FPackageName::GetLongPackagePath(Package);
			for (const FString& N : Never)
			{
				if (IsUnder(Dir, N))
				{
					return true;
				}
			}
			return false;
		};

		TArray<FString> EssentialFolders;
		for (const FSoftObjectPath& Path : Settings()->EssentialLabels)
		{
			EssentialFolders.Add(FPackageName::GetLongPackagePath(Path.GetLongPackageName()));
		}

		TArray<FName> Queue = KeptPackages.Array();
		TSet<FName> Seen(KeptPackages);
		TArray<FString> Missing;
		while (Queue.Num() > 0)
		{
			const FName Package = Queue.Pop(false);
			TArray<FName> Deps;
			AR.GetDependencies(Package, Deps, UE::AssetRegistry::EDependencyCategory::Package);
			for (const FName Dep : Deps)
			{
				if (Seen.Contains(Dep))
				{
					continue;
				}
				Seen.Add(Dep);
				const FString DepName = Dep.ToString();
				if (!IsUnder(DepName, Root) || IsCookedGamePackage(DepName))
				{
					continue;
				}
				if (EssentialFolders.ContainsByPredicate([&DepName](const FString& Folder) { return IsUnder(DepName, Folder); }))
				{
					continue;
				}
				if (IsNever(DepName))
				{
					Missing.Add(FString::Printf(TEXT("%s (used by %s)"), *DepName, *Package.ToString()));
				}
				Queue.Add(Dep);
			}
		}

		Log.Add(Missing.Num() > 0
			? FString::Printf(TEXT("Cook settings updated; %d unlabelled asset(s) need attention."), Missing.Num())
			: TEXT("Cook settings updated; only labelled content is cooked."));
		Log.Add(TEXT(""));
		Log.Add(FString::Printf(TEXT("Labels: %d"), LabelCount));
		Log.Add(FString::Printf(TEXT("Mod chunks: %s"), ChunkLine.IsEmpty() ? TEXT("none") : *ChunkLine));
		Log.Add(FString::Printf(TEXT("Never-cook folders: %d"), Never.Num()));
		Log.Add(FString::Printf(TEXT("Cook everything: %s"), bWasCookAll ? TEXT("turned off") : TEXT("off")));
		if (Missing.Num() > 0)
		{
			AddSection(Log, TEXT("Used but not labelled, so not cooked:"), Missing);
		}
		if (OutMissing)
		{
			*OutMissing = Missing.Num();
		}
		return Never.Num();
	}

	void AllowCookingOf(const TArray<UObject*>& Objects, TArray<FString>* Log)
	{
		TSet<FString> Done;
		for (UObject* Object : Objects)
		{
			if (Object)
			{
				const FString Name = Object->GetOutermost()->GetName();
				if (!Done.Contains(Name))
				{
					Done.Add(Name);
					AllowCooking(Name, Log);
				}
			}
		}
	}
}
