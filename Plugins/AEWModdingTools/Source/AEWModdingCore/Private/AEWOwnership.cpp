#include "AEWOwnership.h"
#include "AEWModdingSettings.h"
#include "AEWPackaging.h"
#include "AEWTableUtils.h"
#include "AssetRegistryModule.h"
#include "Engine/DataTable.h"
#include "Engine/CompositeDataTable.h"
#include "Engine/PrimaryAssetLabel.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "HAL/FileManager.h"

#define LOCTEXT_NAMESPACE "AEWOwnership"

DEFINE_LOG_CATEGORY_STATIC(LogAEWOwnership, Log, All);

namespace AEWOwnership
{
	namespace
	{
		TMap<FString, TMap<FString, FString>> GRows;
		bool GLoaded = false;

		void EnsureLoaded()
		{
			if (!GLoaded)
			{
				Reload();
			}
		}

		bool IsNewTable(const UDataTable* Table)
		{
			if (!Table || Cast<UCompositeDataTable>(Table))
			{
				return false;
			}
			const FString Path = Table->GetPathName();
			return Table->GetName().EndsWith(TEXT("_New")) || Path.Contains(TEXT("/New/"));
		}

		FString FolderOf(const FString& PackageName)
		{
			return FPackageName::GetLongPackagePath(PackageName);
		}

		bool UnderFolder(const FString& PackageName, const FString& Folder)
		{
			return PackageName.StartsWith(Folder + TEXT("/"), ESearchCase::IgnoreCase);
		}

		bool IsIdentChar(TCHAR C)
		{
			return FChar::IsAlnum(C) || C == TEXT('_');
		}

		bool IsPathChar(TCHAR C)
		{
			return IsIdentChar(C) || C == TEXT('/') || C == TEXT('.') || C == TEXT('-') || C == TEXT(':');
		}

		void GatherIds(const UScriptStruct* Struct, const uint8* Row, TArray<int64>& Out)
		{
			for (TFieldIterator<FProperty> It(Struct); It; ++It)
			{
				FNumericProperty* Num = CastField<FNumericProperty>(*It);
				if (!Num || !Num->IsInteger() || Num->ArrayDim != 1)
				{
					continue;
				}
				const FString Name = Num->GetName();
				if (Name.Contains(TEXT("Unlock")) || Name.Contains(TEXT("ItemID")))
				{
					const int64 V = Num->GetSignedIntPropertyValue(Num->ContainerPtrToValuePtr<void>(Row));
					if (V > 0)
					{
						Out.AddUnique(V);
					}
				}
			}
		}
	}

	const FString& SharedOwner()
	{
		static const FString Shared(TEXT("*"));
		return Shared;
	}

	FString RegistryPath()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("AEWMods") / TEXT("RowOwnership.json"));
	}

	FString NormalizeLabel(const FString& LabelPackage)
	{
		FString Out = LabelPackage.TrimStartAndEnd();
		int32 Dot;
		if (Out.FindChar(TEXT('.'), Dot))
		{
			Out.LeftInline(Dot);
		}
		if (Out.EndsWith(TEXT("/")))
		{
			Out.LeftChopInline(1);
		}
		return Out;
	}

	FString ModName(const FString& LabelPackage)
	{
		if (LabelPackage == SharedOwner())
		{
			return LOCTEXT("SharedName", "Shared (all mods)").ToString();
		}
		if (NormalizeLabel(LabelPackage) == NormalizeLabel(AEWPackaging::Settings()->DataTablesLabel))
		{
			return LOCTEXT("EssentialsName", "Essentials").ToString();
		}
		FString Name = FPackageName::GetShortName(NormalizeLabel(LabelPackage));
		Name.RemoveFromStart(TEXT("PAL_"));
		return Name;
	}

	void Reload()
	{
		GRows.Reset();
		GLoaded = true;
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *RegistryPath()))
		{
			return;
		}
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			UE_LOG(LogAEWOwnership, Warning, TEXT("could not read %s"), *RegistryPath());
			return;
		}
		const TSharedPtr<FJsonObject>* Rows = nullptr;
		if (!Root->TryGetObjectField(TEXT("rows"), Rows))
		{
			return;
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& T : (*Rows)->Values)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (!T.Value.IsValid() || !T.Value->TryGetObject(Obj))
			{
				continue;
			}
			TMap<FString, FString>& Map = GRows.FindOrAdd(T.Key);
			for (const TPair<FString, TSharedPtr<FJsonValue>>& R : (*Obj)->Values)
			{
				FString Owner;
				if (R.Value.IsValid() && R.Value->TryGetString(Owner) && !Owner.IsEmpty())
				{
					Map.Add(R.Key, Owner);
				}
			}
		}
	}

	bool Save()
	{
		EnsureLoaded();
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetNumberField(TEXT("version"), 1);
		TSharedRef<FJsonObject> Rows = MakeShared<FJsonObject>();
		TArray<FString> Tables;
		GRows.GetKeys(Tables);
		Tables.Sort();
		for (const FString& T : Tables)
		{
			const TMap<FString, FString>& Map = GRows[T];
			if (Map.Num() == 0)
			{
				continue;
			}
			TArray<FString> Keys;
			Map.GetKeys(Keys);
			Keys.Sort();
			TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
			for (const FString& K : Keys)
			{
				Obj->SetStringField(K, Map[K]);
			}
			Rows->SetObjectField(T, Obj);
		}
		Root->SetObjectField(TEXT("rows"), Rows);
		FString Text;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
		FJsonSerializer::Serialize(Root, Writer);
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(RegistryPath()), true);
		const bool bOk = FFileHelper::SaveStringToFile(Text, *RegistryPath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		if (!bOk)
		{
			UE_LOG(LogAEWOwnership, Error, TEXT("could not write %s"), *RegistryPath());
		}
		return bOk;
	}

	void SetOwner(const FString& TablePath, FName Row, const FString& LabelPackage, bool bSave)
	{
		EnsureLoaded();
		const FString Owner = LabelPackage == SharedOwner() ? LabelPackage : NormalizeLabel(LabelPackage);
		if (TablePath.IsEmpty() || Row.IsNone() || Owner.IsEmpty())
		{
			return;
		}
		GRows.FindOrAdd(TablePath).Add(Row.ToString(), Owner);
		if (bSave)
		{
			Save();
		}
	}

	void SetOwner(const UDataTable* Table, FName Row, const FString& LabelPackage, bool bSave)
	{
		if (Table)
		{
			SetOwner(Table->GetPathName(), Row, LabelPackage, bSave);
		}
	}

	void ClearOwner(const FString& TablePath, FName Row, bool bSave)
	{
		EnsureLoaded();
		if (TMap<FString, FString>* Map = GRows.Find(TablePath))
		{
			Map->Remove(Row.ToString());
			if (Map->Num() == 0)
			{
				GRows.Remove(TablePath);
			}
		}
		if (bSave)
		{
			Save();
		}
	}

	FString GetSetOwner(const FString& TablePath, FName Row)
	{
		EnsureLoaded();
		if (const TMap<FString, FString>* Map = GRows.Find(TablePath))
		{
			if (const FString* Owner = Map->Find(Row.ToString()))
			{
				return *Owner;
			}
		}
		return FString();
	}

	void GetMods(TArray<FModInfo>& Out)
	{
		Out.Reset();
		IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		TSet<FString> Skip;
		if (const UAEWModdingSettings* S = AEWPackaging::Settings())
		{
			Skip.Add(NormalizeLabel(S->DataTablesLabel));
		}
		TArray<FAssetData> Labels;
		AR.GetAssetsByClass(UPrimaryAssetLabel::StaticClass()->GetFName(), Labels, true);
		for (const FAssetData& A : Labels)
		{
			const FString Package = A.PackageName.ToString();
			if (!Package.StartsWith(TEXT("/Game/")) || Skip.Contains(Package))
			{
				continue;
			}
			UPrimaryAssetLabel* Label = Cast<UPrimaryAssetLabel>(A.GetAsset());
			if (!Label)
			{
				continue;
			}
			FModInfo& M = Out.AddDefaulted_GetRef();
			M.Label = Package;
			M.Name = ModName(Package);
			M.Folder = FolderOf(Package);
			M.Chunk = Label->Rules.ChunkId;
			M.bDirectory = Label->bLabelAssetsInMyDirectory;
			for (const TSoftObjectPtr<UObject>& Soft : Label->ExplicitAssets)
			{
				const FString P = Soft.ToSoftObjectPath().GetLongPackageName();
				if (!P.IsEmpty())
				{
					M.Packages.AddUnique(P);
				}
			}
			if (M.bDirectory)
			{
				TArray<FAssetData> InFolder;
				AR.GetAssetsByPath(FName(*M.Folder), InFolder, true);
				for (const FAssetData& F : InFolder)
				{
					if (F.PackageName.ToString() != Package)
					{
						M.Packages.AddUnique(F.PackageName.ToString());
					}
				}
			}
		}
		Out.Sort([](const FModInfo& A, const FModInfo& B) { return A.Name < B.Name; });
	}

	void GetModTables(TArray<UDataTable*>& Out)
	{
		Out.Reset();
		IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		TArray<FAssetData> Assets;
		AR.GetAssetsByClass(UDataTable::StaticClass()->GetFName(), Assets, false);
		for (const FAssetData& A : Assets)
		{
			const FString Path = A.ObjectPath.ToString();
			if (!Path.StartsWith(TEXT("/Game/")))
			{
				continue;
			}
			if (!A.AssetName.ToString().EndsWith(TEXT("_New")) && !Path.Contains(TEXT("/New/")))
			{
				continue;
			}
			UDataTable* Table = Cast<UDataTable>(A.GetAsset());
			if (IsNewTable(Table) && Table->GetRowStruct())
			{
				Out.Add(Table);
			}
		}
		Out.Sort([](const UDataTable& A, const UDataTable& B) { return A.GetName() < B.GetName(); });
	}

	void Collect(TArray<FRowOwner>& Out, TArray<FModInfo>* OutMods)
	{
		EnsureLoaded();
		Out.Reset();
		TArray<FModInfo> Mods;
		GetMods(Mods);

		TSet<FString> Known;
		Known.Add(NormalizeLabel(AEWPackaging::Settings()->DataTablesLabel));	// rows that belong to Essentials_P itself
		TMap<FString, FString> PackageToMod;
		TMap<FString, FString> ShortToMod;
		TSet<FString> Ambiguous;
		TArray<TPair<FString, FString>> Folders;
		for (const FModInfo& M : Mods)
		{
			Known.Add(M.Label);
			if (M.bDirectory)
			{
				Folders.Emplace(M.Folder, M.Label);
			}
			for (const FString& P : M.Packages)
			{
				PackageToMod.Add(P, M.Label);
				const FString Short = FPackageName::GetShortName(P);
				if (Short.Len() < 6 || Ambiguous.Contains(Short))
				{
					continue;
				}
				if (const FString* Prev = ShortToMod.Find(Short))
				{
					if (*Prev != M.Label)
					{
						ShortToMod.Remove(Short);
						Ambiguous.Add(Short);
					}
				}
				else
				{
					ShortToMod.Add(Short, M.Label);
				}
			}
		}
		Folders.Sort([](const TPair<FString, FString>& A, const TPair<FString, FString>& B) { return A.Key.Len() > B.Key.Len(); });

		auto ModForPackage = [&](const FString& Package) -> FString
		{
			if (const FString* M = PackageToMod.Find(Package))
			{
				return *M;
			}
			for (const TPair<FString, FString>& F : Folders)
			{
				if (UnderFolder(Package, F.Key))
				{
					return F.Value;
				}
			}
			return FString();
		};

		TArray<UDataTable*> Tables;
		GetModTables(Tables);

		struct FPending
		{
			int32 Index;
			const UScriptStruct* Struct;
			const uint8* Data;
		};
		TArray<FPending> Rows;
		TMap<int64, FString> IdOwner;

		for (UDataTable* Table : Tables)
		{
			const UScriptStruct* RS = Table->GetRowStruct();
			const FString TablePath = Table->GetPathName();
			const FString TablePackage = Table->GetOutermost()->GetName();
			for (const TPair<FName, uint8*>& R : Table->GetRowMap())
			{
				FRowOwner& O = Out.AddDefaulted_GetRef();
				O.Table = TablePath;
				O.TableName = Table->GetName();
				O.Row = R.Key;
				Rows.Add({ Out.Num() - 1, RS, R.Value });

				const FString Set = GetSetOwner(TablePath, R.Key);
				if (!Set.IsEmpty())
				{
					O.Owner = Set;
					O.How = Set == SharedOwner() ? EHow::Shared : EHow::Set;
					if (O.How == EHow::Set && !Known.Contains(Set))
					{
						O.Detail = LOCTEXT("MissingLabel", "label not found").ToString();
					}
				}
				else if (AEWTables::GetArenaMap(RS))
				{
					// one row holds the entrance swaps of several arenas: packaging gives each mod its own part
					O.Owner = SharedOwner();
					O.How = EHow::Shared;
				}
				else
				{
					FString Text;
					RS->ExportText(Text, R.Value, R.Value, nullptr, PPF_None, nullptr);
					TMap<FString, int32> Votes;
					TMap<FString, FString> Evidence;
					int32 From = 0;
					while (true)
					{
						const int32 At = Text.Find(TEXT("/Game/"), ESearchCase::CaseSensitive, ESearchDir::FromStart, From);
						if (At == INDEX_NONE)
						{
							break;
						}
						int32 End = At;
						while (End < Text.Len() && IsPathChar(Text[End]))
						{
							++End;
						}
						FString Path = Text.Mid(At, End - At);
						From = End;
						int32 Dot;
						if (Path.FindChar(TEXT('.'), Dot))
						{
							Path.LeftInline(Dot);
						}
						if (Path == TablePackage)
						{
							continue;
						}
						const FString Mod = ModForPackage(Path);
						if (!Mod.IsEmpty())
						{
							Votes.FindOrAdd(Mod) += 2;
							if (!Evidence.Contains(Mod))
							{
								Evidence.Add(Mod, Path);
							}
						}
					}
					if (Votes.Num() == 0 && ShortToMod.Num() > 0)
					{
						int32 i = 0;
						while (i < Text.Len())
						{
							if (!IsIdentChar(Text[i]))
							{
								++i;
								continue;
							}
							int32 j = i;
							while (j < Text.Len() && IsIdentChar(Text[j]))
							{
								++j;
							}
							if (j - i >= 6)
							{
								const FString Token = Text.Mid(i, j - i);
								if (const FString* Mod = ShortToMod.Find(Token))
								{
									Votes.FindOrAdd(*Mod) += 1;
									if (!Evidence.Contains(*Mod))
									{
										Evidence.Add(*Mod, Token);
									}
								}
							}
							i = j;
						}
					}
					if (Votes.Num() > 0)
					{
						Votes.ValueSort([](int32 A, int32 B) { return A > B; });
						auto It = Votes.CreateConstIterator();
						O.Owner = It.Key();
						O.How = EHow::Assets;
						O.Detail = Evidence[It.Key()];
						if (Votes.Num() > 1)
						{
							O.Detail += FString::Printf(TEXT(" (+%d other mod%s)"), Votes.Num() - 1, Votes.Num() > 2 ? TEXT("s") : TEXT(""));
						}
					}
				}

				if (O.How == EHow::Set || O.How == EHow::Assets)
				{
					TArray<int64> Ids;
					GatherIds(RS, R.Value, Ids);
					for (int64 Id : Ids)
					{
						if (!IdOwner.Contains(Id))
						{
							IdOwner.Add(Id, O.Owner);
						}
					}
				}
			}
		}

		for (const FPending& P : Rows)
		{
			FRowOwner& O = Out[P.Index];
			if (O.How != EHow::None)
			{
				continue;
			}
			int64 Id = 0;
			const FString* Owner = nullptr;
			if (AEWTables::GetInt(P.Struct, P.Data, TEXT("UniqueID"), Id))
			{
				Owner = IdOwner.Find(Id);
			}
			if (!Owner)
			{
				FString Name = O.Row.ToString();
				if (Name.RemoveFromStart(TEXT("Item")) && Name.IsNumeric())
				{
					Id = FCString::Atoi64(*Name);
					Owner = IdOwner.Find(Id);
				}
			}
			if (Owner)
			{
				O.Owner = *Owner;
				O.How = EHow::Linked;
				O.Detail = FString::Printf(TEXT("unlock %lld"), Id);
			}
		}

		if (OutMods)
		{
			*OutMods = MoveTemp(Mods);
		}
	}

	void RowsForMod(const FString& LabelPackage, bool bIncludeShared, TMap<FString, TArray<FName>>& Out)
	{
		Out.Reset();
		const FString Label = NormalizeLabel(LabelPackage);
		TArray<FRowOwner> Rows;
		Collect(Rows);
		for (const FRowOwner& R : Rows)
		{
			if (R.Owner == Label || (bIncludeShared && R.How == EHow::Shared))
			{
				Out.FindOrAdd(R.Table).Add(R.Row);
			}
		}
	}

	int32 Prune(TArray<FString>* Log)
	{
		EnsureLoaded();
		TArray<FModInfo> Mods;
		GetMods(Mods);
		TSet<FString> Known;
		Known.Add(NormalizeLabel(AEWPackaging::Settings()->DataTablesLabel));
		for (const FModInfo& M : Mods)
		{
			Known.Add(M.Label);
		}
		int32 Removed = 0;
		for (auto T = GRows.CreateIterator(); T; ++T)
		{
			const UDataTable* Table = LoadObject<UDataTable>(nullptr, *T.Key(), nullptr, LOAD_NoWarn | LOAD_Quiet);
			for (auto R = T.Value().CreateIterator(); R; ++R)
			{
				FString Why;
				if (!Table)
				{
					Why = TEXT("table gone");
				}
				else if (!Table->GetRowMap().Contains(FName(*R.Key())))
				{
					Why = TEXT("row gone");
				}
				else if (R.Value() != SharedOwner() && !Known.Contains(R.Value()))
				{
					Why = TEXT("label gone");
				}
				if (!Why.IsEmpty())
				{
					if (Log)
					{
						Log->Add(FString::Printf(TEXT("%s %s: %s (%s)"), *FPackageName::ObjectPathToObjectName(T.Key()), *R.Key(), *Why, *ModName(R.Value())));
					}
					R.RemoveCurrent();
					++Removed;
				}
			}
			if (T.Value().Num() == 0)
			{
				T.RemoveCurrent();
			}
		}
		if (Removed > 0)
		{
			Save();
		}
		return Removed;
	}

	FText HowText(EHow How)
	{
		switch (How)
		{
		case EHow::Set: return LOCTEXT("HowSet", "set");
		case EHow::Shared: return LOCTEXT("HowShared", "shared");
		case EHow::Assets: return LOCTEXT("HowAssets", "assets");
		case EHow::Linked: return LOCTEXT("HowLinked", "linked");
		default: return LOCTEXT("HowNone", "-");
		}
	}
}

#undef LOCTEXT_NAMESPACE
