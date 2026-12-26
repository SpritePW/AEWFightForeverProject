#include "AEWStandalone.h"
#include "AEWModdingSettings.h"
#include "AEWOwnership.h"
#include "AEWPackaging.h"
#include "AEWTableUtils.h"
#include "AEWToolUI.h"

#include "AssetRegistryModule.h"
#include "Containers/Ticker.h"
#include "DataTableEditorUtils.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/CompositeDataTable.h"
#include "Engine/DataTable.h"
#include "Engine/PrimaryAssetLabel.h"
#include "Engine/UserDefinedEnum.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "AEWStandalone"

DEFINE_LOG_CATEGORY_STATIC(LogAEWStandalone, Log, All);

namespace AEWStandalone
{
	namespace
	{
		struct FTableSnap
		{
			TStrongObjectPtr<UDataTable> Table;
			FString Path;
			TArray<FName> Names;
			TArray<TSharedPtr<AEWTables::FRowBuffer>> Rows;
		};

		struct FLabelSnap
		{
			TStrongObjectPtr<UPrimaryAssetLabel> Label;
			FString Package;
			EPrimaryAssetCookRule Rule = EPrimaryAssetCookRule::Unknown;
			bool bTables = false;
		};

		// The arena list in the data tables label (EArenaID). Essentials_P gets its first Keep entries, a mod the game's own ones and
		// those of its arenas.
		struct FEnumSnap
		{
			TStrongObjectPtr<UUserDefinedEnum> Enum;
			TArray<TPair<FName, int64>> Entries;	// without _MAX
			TMap<FName, FText> Display;
			int32 Keep = 0;
			TMap<int64, FString> Owner;				// mod arena -> label
		};

		// One BuildCookRun. With bTables, one unit and its trimmed tables; without, any number of units and no tables.
		struct FPass
		{
			TArray<int32> Units;
			bool bTables = false;
			bool bEssentials = false;	// Essentials_P: all tables with only the Essential Mods' rows, and their assets
		};

		// "Essentials"
		FString EssentialsZip()
		{
			return AEWPackaging::EssentialsPak().LeftChop(2);
		}

		// The pak in a mod's zip with its rows, for the Table Merger
		const TCHAR* ModTablesPak = TEXT("DataTables_P");

		struct FRun
		{
			TArray<FUnit> Units;
			FUnit Essentials;
			TArray<FPass> Passes;
			int32 Index = -1;
			FString PackageFolder;
			FString OutDir;
			FDateTime LaunchTime;
			bool bWaiting = false;
			bool bStopRequested = false;
			TArray<FTableSnap> Tables;
			TArray<TStrongObjectPtr<UDataTable>> Composites;
			TArray<FLabelSnap> Labels;
			TArray<FEnumSnap> Enums;
			TArray<TSoftObjectPtr<UObject>> LabelExtras;	// what the data tables label holds besides tables (EArenaID)
			TArray<FString> Log;
			TArray<FString> Done;
			TArray<FString> Failed;
		};

		TUniquePtr<FRun> GRun;
		FDelegateHandle GTicker;
		FDateTime GHandled = FDateTime::MinValue();

		FString WorkDir()
		{
			return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("AEWStandalone"));
		}

		FString MarkerPath()
		{
			return WorkDir() / TEXT("InProgress.json");
		}

		FString BackupDir()
		{
			return WorkDir() / TEXT("Backup");
		}

		void Notify(const FString& Text, SNotificationItem::ECompletionState State = SNotificationItem::CS_None, float Expire = 8.f)
		{
			if (!FSlateApplication::IsInitialized())
			{
				return;
			}
			FNotificationInfo Info(FText::FromString(Text));
			Info.ExpireDuration = Expire;
			Info.bUseLargeFont = false;
			if (TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info))
			{
				Item->SetCompletionState(State);
			}
		}

		FString ZipFor(int32 Chunk, const FString& Fallback)
		{
			for (const FAEWChunkOutput& Out : AEWPackaging::Settings()->ChunkOutputs)
			{
				if (Out.ChunkId != Chunk)
				{
					continue;
				}
				if (!Out.Zip.TrimStartAndEnd().IsEmpty())
				{
					return AEWPackaging::CleanModName(Out.Zip);
				}
				if (!Out.Name.TrimStartAndEnd().IsEmpty())
				{
					return AEWPackaging::CleanModName(Out.Name);
				}
			}
			return AEWPackaging::CleanModName(Fallback);
		}

		FString ReadTail(const FString& Path, int64 Bytes)
		{
			TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path, FILEREAD_AllowWrite));
			if (!Reader)
			{
				return FString();
			}
			const int64 Size = Reader->TotalSize();
			const int64 From = FMath::Max<int64>(0, Size - Bytes);
			TArray<uint8> Data;
			Data.SetNumUninitialized(Size - From);
			Reader->Seek(From);
			Reader->Serialize(Data.GetData(), Data.Num());
			Data.Add(0);
			return FString(UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(Data.GetData())));
		}

		void AddIndented(TArray<FString>& Log, const TArray<FString>& Lines)
		{
			for (const FString& Line : Lines)
			{
				Log.Add(Line.IsEmpty() ? Line : TEXT("    ") + Line);
			}
		}

		void DeleteBackup()
		{
			IFileManager::Get().Delete(*MarkerPath(), false, true, true);
			IFileManager::Get().DeleteDirectory(*BackupDir(), false, true);
		}

		bool WriteBackup(const TArray<UPackage*>& Packages, TArray<FString>& Log)
		{
			IFileManager& FM = IFileManager::Get();
			FM.DeleteDirectory(*BackupDir(), false, true);
			FM.MakeDirectory(*BackupDir(), true);
			TArray<TSharedPtr<FJsonValue>> Entries;
			int32 N = 0;
			for (UPackage* Package : Packages)
			{
				const FString Name = Package->GetName();
				FString File;
				if (!FPackageName::DoesPackageExist(Name, nullptr, &File))
				{
					Log.Add(TEXT("warning: no file on disk for ") + Name + TEXT("; it is not backed up."));
					continue;
				}
				File = FPaths::ConvertRelativePathToFull(File);
				TArray<FString> Files = { File };
				const FString Uexp = FPaths::ChangeExtension(File, TEXT(".uexp"));
				if (FM.FileExists(*Uexp))
				{
					Files.Add(Uexp);
				}
				for (const FString& F : Files)
				{
					const FString Backup = BackupDir() / FString::Printf(TEXT("%04d_%s"), N++, *FPaths::GetCleanFilename(F));
					if (FM.Copy(*Backup, *F, true, true) != COPY_OK)
					{
						Log.Add(TEXT("error: could not back up ") + F);
						return false;
					}
					TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
					Entry->SetStringField(TEXT("package"), Name);
					Entry->SetStringField(TEXT("file"), F);
					Entry->SetStringField(TEXT("backup"), Backup);
					Entries.Add(MakeShared<FJsonValueObject>(Entry));
				}
			}
			TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetNumberField(TEXT("version"), 1);
			Root->SetArrayField(TEXT("entries"), Entries);
			FString Text;
			FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Text));
			if (!FFileHelper::SaveStringToFile(Text, *MarkerPath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			{
				Log.Add(TEXT("error: could not write ") + MarkerPath());
				return false;
			}
			return true;
		}

		bool OwnsArena(const FRun& Run, const FUnit& Unit, int64 Arena)
		{
			for (const FEnumSnap& Snap : Run.Enums)
			{
				if (const FString* Owner = Snap.Owner.Find(Arena))
				{
					return Unit.Labels.Contains(*Owner);
				}
			}
			return false;
		}

		// Unit: keep only its rows. No unit: all rows back.
		void ApplyRows(FRun& Run, const FUnit* Unit)
		{
			for (FTableSnap& Snap : Run.Tables)
			{
				UDataTable* Table = Snap.Table.Get();
				if (!Table)
				{
					continue;
				}
				const TSet<FName>* Keep = Unit ? Unit->Rows.Find(Snap.Path) : nullptr;
				FDataTableEditorUtils::BroadcastPreChange(Table, FDataTableEditorUtils::EDataTableChangeInfo::RowList);
				Table->EmptyTable();
				const FMapProperty* ArenaMap = Unit ? AEWTables::GetArenaMap(Table->GetRowStruct()) : nullptr;
				for (int32 i = 0; i < Snap.Names.Num(); ++i)
				{
					if (Unit && !(Keep && Keep->Contains(Snap.Names[i])))
					{
						continue;
					}
					if (ArenaMap)
					{
						// entrance swaps: only those of this mod's arenas
						AEWTables::FRowBuffer Part(Table->GetRowStruct(), Snap.Rows[i]->Memory);
						int32 Removed = 0;
						const int32 Own = AEWTables::FilterArenaMap(ArenaMap, Part.Memory, [&Run, Unit](int64 Arena) { return OwnsArena(Run, *Unit, Arena); }, &Removed);
						if (Own > 0 || Removed == 0)
						{
							Table->AddRow(Snap.Names[i], Part.AsRow());
						}
						continue;
					}
					Table->AddRow(Snap.Names[i], Snap.Rows[i]->AsRow());
				}
				Table->MarkPackageDirty();
				FDataTableEditorUtils::BroadcastPostChange(Table, FDataTableEditorUtils::EDataTableChangeInfo::RowList);
			}
			for (TStrongObjectPtr<UDataTable>& Composite : Run.Composites)
			{
				if (Composite.IsValid())
				{
					AEWTables::RefreshComposite(Composite.Get());
				}
			}
		}

		bool OwnsEntries(const FRun& Run, const FUnit& Unit, const FSoftObjectPath& Enum)
		{
			for (const FEnumSnap& Snap : Run.Enums)
			{
				if (!Snap.Enum.IsValid() || !(FSoftObjectPath(Snap.Enum.Get()) == Enum))
				{
					continue;
				}
				for (const TPair<int64, FString>& Entry : Snap.Owner)
				{
					if (Unit.Labels.Contains(Entry.Value))
					{
						return true;
					}
				}
			}
			return false;
		}

		void ApplyLabels(FRun& Run, const FPass* Pass)
		{
			// A mod's pack: of what isn't a table, only the enums it adds entries to. The tables are set by RebuildTableLabels.
			const FUnit* Mod = Pass && Pass->bTables && !Pass->bEssentials ? &Run.Units[Pass->Units[0]] : nullptr;
			for (FLabelSnap& Snap : Run.Labels)
			{
				UPrimaryAssetLabel* Label = Snap.bTables ? Snap.Label.Get() : nullptr;
				if (!Label)
				{
					continue;
				}
				for (const TSoftObjectPtr<UObject>& Extra : Run.LabelExtras)
				{
					const bool bWant = !Mod || OwnsEntries(Run, *Mod, Extra.ToSoftObjectPath());
					if (bWant == Label->ExplicitAssets.Contains(Extra))
					{
						continue;
					}
					if (bWant)
					{
						Label->ExplicitAssets.Add(Extra);
					}
					else
					{
						Label->ExplicitAssets.Remove(Extra);
					}
					Label->MarkPackageDirty();
				}
			}

			TSet<FString> Cook;
			if (Pass)
			{
				for (const int32 U : Pass->Units)
				{
					Cook.Append(Run.Units[U].Labels);
				}
				if (Pass->bEssentials)
				{
					Cook.Append(Run.Essentials.Labels);
				}
			}
			for (FLabelSnap& Snap : Run.Labels)
			{
				UPrimaryAssetLabel* Label = Snap.Label.Get();
				if (!Label)
				{
					continue;
				}
				EPrimaryAssetCookRule Want = Snap.Rule;
				if (Pass)
				{
					const bool bCook = Snap.bTables ? Pass->bTables : Cook.Contains(Snap.Package);
					Want = bCook ? EPrimaryAssetCookRule::AlwaysCook : EPrimaryAssetCookRule::DevelopmentCook;
				}
				if (Label->Rules.CookRule != Want)
				{
					Label->Rules.CookRule = Want;
					Label->MarkPackageDirty();
				}
			}
		}

		// Unit: only the entries that go with it. No unit: all entries back.
		void ApplyEnums(FRun& Run, const FUnit* Unit, bool bEssentials)
		{
			for (FEnumSnap& Snap : Run.Enums)
			{
				UUserDefinedEnum* Enum = Snap.Enum.Get();
				if (!Enum)
				{
					continue;
				}
				TArray<TPair<FName, int64>> Entries = Snap.Entries;
				TMap<FName, FText> Display = Snap.Display;
				if (Unit)
				{
					// UE numbers the entries of a loaded enum by position, so a mod's arena gets another value in its own pack. Its
					// name (NewEnumerator<arena>) stays, and that is what the rows are saved with and the Table Merger reads.
					Entries.Reset();
					for (int32 i = 0; i < Snap.Entries.Num(); ++i)
					{
						const int64 Value = Snap.Entries[i].Value;
						if (bEssentials ? i < Snap.Keep : (Value < AEWTables::GameArenas || OwnsArena(Run, *Unit, Value)))
						{
							Entries.Add(Snap.Entries[i]);
							continue;
						}
						FString Short = Snap.Entries[i].Key.ToString();
						Short.RemoveFromStart(Enum->GetName() + TEXT("::"));
						Display.Remove(FName(*Short));
					}
				}
				Enum->SetEnums(Entries, UEnum::ECppForm::Namespaced);
				Enum->DisplayNameMap = Display;
				Enum->MarkPackageDirty();
			}
		}

		// Entries at the end of an enum that only rows of other mods use are left out of Essentials_P: the Table Merger adds
		// them back for the mods it merges. Entries in the middle stay: removing them would renumber the ones after.
		void CollectEnums(FRun& Run, bool bEssentialsOnly)
		{
			TArray<AEWOwnership::FRowOwner> Rows;
			TArray<AEWOwnership::FModInfo> Mods;
			AEWOwnership::Collect(Rows, &Mods);
			TSet<FString> OtherMods;
			for (const AEWOwnership::FModInfo& M : Mods)
			{
				if (!AEWPackaging::IsEssentialLabel(M.Label))
				{
					OtherMods.Add(M.Label);
				}
			}

			TArray<UUserDefinedEnum*> Enums;
			for (const FLabelSnap& Snap : Run.Labels)
			{
				if (!Snap.bTables || !Snap.Label.IsValid())
				{
					continue;
				}
				for (const TSoftObjectPtr<UObject>& Soft : Snap.Label->ExplicitAssets)
				{
					if (UUserDefinedEnum* Enum = Cast<UUserDefinedEnum>(Soft.LoadSynchronous()))
					{
						Enums.AddUnique(Enum);
					}
				}
			}

			for (UUserDefinedEnum* Enum : Enums)
			{
				TSet<int64> Needed;
				TMap<int64, FString> Extra;
				TMap<int64, FString> Owner;
				for (const AEWOwnership::FRowOwner& R : Rows)
				{
					const UDataTable* Table = LoadObject<UDataTable>(nullptr, *R.Table, nullptr, LOAD_NoWarn | LOAD_Quiet);
					uint8* const* Data = Table ? Table->GetRowMap().Find(R.Row) : nullptr;
					if (!Data || !Table->GetRowStruct())
					{
						continue;
					}
					for (TFieldIterator<FByteProperty> It(Table->GetRowStruct()); It; ++It)
					{
						if (It->Enum != Enum)
						{
							continue;
						}
						const int64 Value = It->GetPropertyValue_InContainer(*Data);
						if (Value >= AEWTables::GameArenas && !R.Owner.IsEmpty() && R.Row.ToString() == LexToString(Value))
						{
							Owner.Add(Value, R.Owner);		// the arena's own row
						}
						if (OtherMods.Contains(R.Owner))
						{
							Extra.Add(Value, R.Owner);
						}
						else
						{
							Needed.Add(Value);
						}
					}
				}

				FEnumSnap Snap;
				Snap.Enum.Reset(Enum);
				Snap.Owner = Owner;
				Snap.Display = Enum->DisplayNameMap;
				for (int32 i = 0; i < Enum->NumEnums(); ++i)
				{
					if (!Enum->GetNameStringByIndex(i).EndsWith(TEXT("_MAX")))
					{
						Snap.Entries.Emplace(Enum->GetNameByIndex(i), Enum->GetValueByIndex(i));
					}
				}
				Snap.Keep = Snap.Entries.Num();
				while (bEssentialsOnly && Snap.Keep > 0)
				{
					const int64 Value = Snap.Entries[Snap.Keep - 1].Value;
					const FString* Other = Extra.Find(Value);
					if (!Other || Needed.Contains(Value))
					{
						break;
					}
					--Snap.Keep;
					Run.Log.Add(FString::Printf(TEXT("Left out of %s: %lld, %s (the Table Merger adds it)"), *Enum->GetName(), Value, *AEWOwnership::ModName(*Other)));
				}
				if (Snap.Entries.Num() > AEWTables::GameArenas)
				{
					Run.Enums.Add(MoveTemp(Snap));
				}
			}
		}

		TArray<FString> PassZips(const FRun& Run, const FPass& Pass)
		{
			TArray<FString> Out;
			if (Pass.bEssentials)
			{
				Out.Add(EssentialsZip());
			}
			for (const int32 U : Pass.Units)
			{
				Out.Add(Run.Units[U].Zip);
			}
			return Out;
		}

		FString PassName(const FRun& Run, const FPass& Pass)
		{
			if (Pass.bEssentials)
			{
				return EssentialsZip();
			}
			if (Pass.bTables)
			{
				return Run.Units[Pass.Units[0]].Zip;
			}
			TArray<FString> Names;
			for (const int32 U : Pass.Units)
			{
				Names.Add(Run.Units[U].Zip);
			}
			return FString::Printf(TEXT("%d mod(s) without table rows (%s)"), Names.Num(), *FString::Join(Names, TEXT(", ")));
		}

		TArray<UPackage*> RunPackages(const FRun& Run)
		{
			TArray<UPackage*> Out;
			for (const FTableSnap& Snap : Run.Tables)
			{
				if (Snap.Table.IsValid())
				{
					Out.AddUnique(Snap.Table->GetOutermost());
				}
			}
			for (const TStrongObjectPtr<UDataTable>& Composite : Run.Composites)
			{
				if (Composite.IsValid())
				{
					Out.AddUnique(Composite->GetOutermost());
				}
			}
			for (const FLabelSnap& Snap : Run.Labels)
			{
				if (Snap.Label.IsValid())
				{
					Out.AddUnique(Snap.Label->GetOutermost());
				}
			}
			for (const FEnumSnap& Snap : Run.Enums)
			{
				if (Snap.Enum.IsValid())
				{
					Out.AddUnique(Snap.Enum->GetOutermost());
				}
			}
			return Out;
		}

		bool SaveAll(const FRun& Run)
		{
			return UEditorLoadingAndSavingUtils::SavePackages(RunPackages(Run), false);
		}

		void Finish(bool bCompleted);

		void BeginStep()
		{
			FRun& Run = *GRun;
			++Run.Index;
			if (Run.Index >= Run.Passes.Num())
			{
				Finish(true);
				return;
			}
			const FPass& Pass = Run.Passes[Run.Index];
			TArray<FString> Chunks;
			for (const int32 U : Pass.Units)
			{
				for (const int32 Chunk : Run.Units[U].Chunks)
				{
					Chunks.Add(FString::FromInt(Chunk));
				}
			}
			Run.Log.Add(FString());
			if (Pass.bEssentials)
			{
				Run.Log.Add(FString::Printf(TEXT("[%d/%d] %s: all tables, %d row(s) of the essential mods, %d shared, chunk %d. Mods: %s"), Run.Index + 1, Run.Passes.Num(),
					*AEWPackaging::EssentialsPak(), Run.Essentials.Owned, Run.Essentials.Shared, AEWPackaging::EssentialsChunk(),
					Run.Essentials.Mods.Num() > 0 ? *FString::Join(Run.Essentials.Mods, TEXT(", ")) : TEXT("none")));
			}
			else if (Pass.bTables)
			{
				const FUnit& Unit = Run.Units[Pass.Units[0]];
				Run.Log.Add(FString::Printf(TEXT("[%d/%d] %s: %d own row(s), %d shared, chunk %s"),
					Run.Index + 1, Run.Passes.Num(), *Unit.Zip, Unit.Owned, Unit.Shared, *FString::Join(Chunks, TEXT(", "))));
			}
			else
			{
				Run.Log.Add(FString::Printf(TEXT("[%d/%d] %s, chunk %s, no tables"),
					Run.Index + 1, Run.Passes.Num(), *PassName(Run, Pass), *FString::Join(Chunks, TEXT(", "))));
			}

			const FUnit* Unit = Pass.bEssentials ? &Run.Essentials : (Pass.bTables ? &Run.Units[Pass.Units[0]] : nullptr);
			ApplyRows(Run, Unit);
			ApplyEnums(Run, Unit, Pass.bEssentials);
			for (const FEnumSnap& Snap : Run.Enums)
			{
				for (const TPair<int64, FString>& Arena : Snap.Owner)
				{
					if (Unit && !Pass.bEssentials && Unit->Labels.Contains(Arena.Value))
					{
						Run.Log.Add(FString::Printf(TEXT("    %s: arena %lld"), *Snap.Enum->GetName(), Arena.Key));
					}
				}
			}
			ApplyLabels(Run, &Pass);
			if (!SaveAll(Run))
			{
				Run.Log.Add(TEXT("error: could not save the tables and labels."));
				Run.Failed.Append(PassZips(Run, Pass));
				Finish(false);
				return;
			}
			TArray<FString> Sub;
			// Essentials_P: every extended table in the project, changed or not
			TArray<UDataTable*> Used;
			if (Pass.bEssentials)
			{
				AEWPackaging::GetExtendedTables(Used, &Sub);
			}
			AEWPackaging::RebuildTableLabels(Sub, Pass.bEssentials ? AEWPackaging::ETableLabels::All
				: (Pass.bTables ? AEWPackaging::ETableLabels::ModRows : AEWPackaging::ETableLabels::Changed), Pass.bEssentials ? &Used : nullptr);
			AEWPackaging::CookOnlyLabelledContent(Sub);
			AddIndented(Run.Log, Sub);

			Run.LaunchTime = FDateTime::UtcNow() - FTimespan::FromSeconds(2.0);
			if (!AEWPackaging::LaunchPackage(Run.PackageFolder, Run.Index == 0))
			{
				Run.Log.Add(TEXT("error: could not start packaging."));
				Run.Failed.Append(PassZips(Run, Pass));
				Finish(false);
				return;
			}
			Run.bWaiting = true;
			Notify(FString::Printf(TEXT("Packaging %d/%d: %s"), Run.Index + 1, Run.Passes.Num(), *PassName(Run, Pass)));
		}

		void Finish(bool bCompleted)
		{
			FRun& Run = *GRun;
			Run.bWaiting = false;

			ApplyRows(Run, nullptr);
			ApplyEnums(Run, nullptr, false);
			ApplyLabels(Run, nullptr);
			const bool bSaved = SaveAll(Run);
			TArray<FString> Sub;
			AEWPackaging::RebuildTableLabels(Sub);
			AEWPackaging::CookOnlyLabelledContent(Sub);
			Run.Log.Add(FString());
			Run.Log.Add(TEXT("Tables and labels restored."));
			AddIndented(Run.Log, Sub);
			if (bSaved)
			{
				DeleteBackup();
			}
			else
			{
				Run.Log.Add(TEXT("warning: could not save the restored tables. The original files are still in ") + BackupDir()
					+ TEXT(". Close the editor without saving and reopen it to restore them."));
			}

			TArray<FString> Head;
			Head.Add(FString::Printf(TEXT("Packaged mods: %d done, %d failed%s"), Run.Done.Num(), Run.Failed.Num(),
				bCompleted ? TEXT("") : TEXT(" (run stopped)")));
			if (!Run.OutDir.IsEmpty())
			{
				Head.Add(TEXT("Output: ") + Run.OutDir);
			}
			if (Run.Done.Num() > 0)
			{
				Head.Add(TEXT("Packaged: ") + FString::Join(Run.Done, TEXT(", ")));
			}
			if (Run.Failed.Num() > 0)
			{
				Head.Add(TEXT("Failed: ") + FString::Join(Run.Failed, TEXT(", ")));
			}
			Run.Log.Insert(Head, 0);

			const FString LogDir = Run.OutDir.IsEmpty() ? WorkDir() : Run.OutDir;
			IFileManager::Get().MakeDirectory(*LogDir, true);
			FFileHelper::SaveStringArrayToFile(Run.Log, *(LogDir / TEXT("PackagedMods.txt")));
			for (const FString& Line : Run.Log)
			{
				UE_LOG(LogAEWStandalone, Display, TEXT("%s"), *Line);
			}

			const bool bClean = bCompleted && Run.Failed.Num() == 0;
			const FString Summary = Head[0];
			TArray<FString> Shown = Run.Log;
			GRun.Reset();

			Notify(Summary, bClean ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail, 12.f);
			if (!bClean)
			{
				const FText Title = LOCTEXT("Title", "Package Project");
				if (Shown.Num() > 60)
				{
					Shown.SetNum(60);
					Shown.Add(TEXT("... see PackagedMods.txt"));
				}
				FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Join(Shown, TEXT("\n"))), &Title);
			}
		}

		bool TickRun(float)
		{
			if (!GRun.IsValid())
			{
				GTicker.Reset();
				return false;
			}
			FRun& Run = *GRun;
			if (Run.bStopRequested)
			{
				Run.Log.Add(FString());
				Run.Log.Add(TEXT("Stopped."));
				Finish(false);
				GTicker.Reset();
				return false;
			}
			if (!Run.bWaiting || GIsSavingPackage || IsGarbageCollecting())
			{
				return true;
			}
			const FString UatLog = AEWPackaging::UatLogPath();
			const FDateTime Stamp = IFileManager::Get().GetTimeStamp(*UatLog);
			if (Stamp == FDateTime::MinValue() || Stamp < Run.LaunchTime)
			{
				return true;
			}
			const FString End = ReadTail(UatLog, 1200);
			const bool bOk = End.Contains(TEXT("ExitCode=0 (Success)"));
			if (!bOk && !End.Contains(TEXT("exiting with ExitCode=")))
			{
				return true;
			}
			GHandled = FMath::Max(GHandled, Stamp);
			Run.bWaiting = false;
			const FPass Pass = Run.Passes[Run.Index];
			if (!bOk)
			{
				Run.Log.Add(TEXT("error: packaging failed. See ") + UatLog);
				Run.Failed.Append(PassZips(Run, Pass));
				Finish(false);
				GTicker.Reset();
				return false;
			}

			TArray<FString> Sub;
			FString PaksDir;
			FString ArchiveDir;
			bool bMove = false;
			const bool bFound = AEWPackaging::FindLastPackagePaks(PaksDir, ArchiveDir, bMove, Sub);
			if (bFound && Run.OutDir.IsEmpty())
			{
				Run.OutDir = AEWPackaging::OutputFolderFor(ArchiveDir);
				IFileManager::Get().MakeDirectory(*Run.OutDir, true);
			}
			if (Pass.bEssentials)
			{
				const int32 Files = bFound ? AEWPackaging::ProcessStandaloneChunks(PaksDir, Run.OutDir, EssentialsZip(), TArray<int32>(), AEWPackaging::EssentialsPak(), Run.LaunchTime, Sub, bMove) : 0;
				(Files > 0 ? Run.Done : Run.Failed).Add(EssentialsZip());
			}
			for (const int32 U : Pass.Units)
			{
				const FUnit& Unit = Run.Units[U];
				const int32 Files = bFound ? AEWPackaging::ProcessStandaloneChunks(PaksDir, Run.OutDir, Unit.Zip, Unit.Chunks, Pass.bTables ? FString(ModTablesPak) : FString(), Run.LaunchTime, Sub, bMove) : 0;
				(Files > 0 ? Run.Done : Run.Failed).Add(Unit.Zip);
			}
			AddIndented(Run.Log, Sub);

			BeginStep();
			if (!GRun.IsValid())
			{
				GTicker.Reset();
				return false;
			}
			return true;
		}

		void CollectComposites(FRun& Run)
		{
			IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
			TSet<const UDataTable*> Leaves;
			TArray<FName> Queue;
			TSet<FName> Seen;
			for (const FTableSnap& Snap : Run.Tables)
			{
				Leaves.Add(Snap.Table.Get());
				const FName Package = Snap.Table->GetOutermost()->GetFName();
				Queue.Add(Package);
				Seen.Add(Package);
			}
			TArray<UDataTable*> Found;
			while (Queue.Num() > 0)
			{
				const FName Package = Queue.Pop(false);
				TArray<FName> Refs;
				AR.GetReferencers(Package, Refs, UE::AssetRegistry::EDependencyCategory::Package);
				for (const FName Ref : Refs)
				{
					if (Seen.Contains(Ref))
					{
						continue;
					}
					Seen.Add(Ref);
					TArray<FAssetData> Assets;
					AR.GetAssetsByPackageName(Ref, Assets);
					for (const FAssetData& A : Assets)
					{
						if (A.AssetClass != UCompositeDataTable::StaticClass()->GetFName())
						{
							continue;
						}
						if (UDataTable* Composite = Cast<UCompositeDataTable>(A.GetAsset()))
						{
							Found.AddUnique(Composite);
							Queue.Add(Ref);
						}
					}
				}
			}

			TMap<const UDataTable*, int32> Memo;
			TFunction<int32(const UDataTable*)> Depth = [&](const UDataTable* Table) -> int32
			{
				if (!Cast<UCompositeDataTable>(Table))
				{
					return 0;
				}
				if (const int32* Known = Memo.Find(Table))
				{
					return *Known;
				}
				Memo.Add(Table, 1);
				int32 D = 0;
				for (UDataTable* Parent : AEWTables::GetParents(Table))
				{
					D = FMath::Max(D, Depth(Parent));
				}
				Memo.Add(Table, D + 1);
				return D + 1;
			};

			TArray<TPair<int32, UDataTable*>> Ordered;
			for (UDataTable* Composite : Found)
			{
				TArray<const UDataTable*> Sources;
				AEWTables::GetSourceTables(Composite, Sources);
				if (Sources.ContainsByPredicate([&Leaves](const UDataTable* T) { return Leaves.Contains(T); }))
				{
					Ordered.Emplace(Depth(Composite), Composite);
				}
			}
			Ordered.StableSort([](const TPair<int32, UDataTable*>& A, const TPair<int32, UDataTable*>& B) { return A.Key < B.Key; });
			for (const TPair<int32, UDataTable*>& Pair : Ordered)
			{
				Run.Composites.Emplace(Pair.Value);
			}
		}
	}

	void GetUnits(TArray<FUnit>& Out, TArray<FString>* OutUnowned)
	{
		Out.Reset();
		TArray<AEWOwnership::FRowOwner> Rows;
		TArray<AEWOwnership::FModInfo> Mods;
		AEWOwnership::Collect(Rows, &Mods);

		TMap<FString, int32> ByZip;
		TMap<FString, int32> LabelUnit;
		TSet<FString> NotCooked;
		NotCooked.Add(AEWOwnership::NormalizeLabel(AEWPackaging::Settings()->DataTablesLabel));		// Essentials' own rows
		for (const AEWOwnership::FModInfo& M : Mods)
		{
			if (AEWPackaging::IsEssentialLabel(M.Label) || M.Chunk == AEWPackaging::EssentialsChunk())
			{
				NotCooked.Add(M.Label);		// in Essentials_P: its rows don't count as unowned
				continue;
			}
			if (M.Chunk <= 0)
			{
				continue;
			}
			const FString Object = M.Label + TEXT(".") + FPackageName::GetShortName(M.Label);
			const UPrimaryAssetLabel* Label = LoadObject<UPrimaryAssetLabel>(nullptr, *Object, nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Label || Label->Rules.CookRule == EPrimaryAssetCookRule::NeverCook || Label->Rules.CookRule == EPrimaryAssetCookRule::DevelopmentCook)
			{
				NotCooked.Add(M.Label);
				continue;
			}
			const FString Zip = ZipFor(M.Chunk, M.Name);
			const FString Key = Zip.ToLower();
			// Mods in the same chunk are one pak, also when the chunk has no name yet.
			int32 Index = Out.IndexOfByPredicate([&M](const FUnit& Unit) { return Unit.Chunks.Contains(M.Chunk); });
			if (Index == INDEX_NONE)
			{
				const int32* Known = ByZip.Find(Key);
				Index = Known ? *Known : INDEX_NONE;
			}
			if (Index == INDEX_NONE)
			{
				Index = Out.AddDefaulted();
				Out[Index].Zip = Zip;
				ByZip.Add(Key, Index);
			}
			FUnit& Unit = Out[Index];
			Unit.Chunks.AddUnique(M.Chunk);
			Unit.Labels.AddUnique(M.Label);
			Unit.Mods.AddUnique(M.Name);
			LabelUnit.Add(M.Label, Index);
		}

		for (const AEWOwnership::FRowOwner& R : Rows)
		{
			if (R.How == AEWOwnership::EHow::Shared)
			{
				for (FUnit& Unit : Out)
				{
					Unit.Rows.FindOrAdd(R.Table).Add(R.Row);
					++Unit.Shared;
				}
				continue;
			}
			const int32* Index = R.Owner.IsEmpty() ? nullptr : LabelUnit.Find(R.Owner);
			if (Index)
			{
				Out[*Index].Rows.FindOrAdd(R.Table).Add(R.Row);
				++Out[*Index].Owned;
			}
			else if (OutUnowned && !NotCooked.Contains(R.Owner))
			{
				FString Line = R.TableName + TEXT(": ") + R.Row.ToString();
				if (!R.Owner.IsEmpty())
				{
					Line += TEXT(" (") + AEWOwnership::ModName(R.Owner) + TEXT(" has no chunk)");
				}
				OutUnowned->Add(Line);
			}
		}
		for (FUnit& Unit : Out)
		{
			Unit.Chunks.Sort();
		}
		Out.Sort([](const FUnit& A, const FUnit& B) { return A.Zip < B.Zip; });
	}

	// The Essential Mods as one unit: their labels, their rows and the shared rows.
	static void GetEssentials(FUnit& Out)
	{
		Out = FUnit();
		Out.Zip = EssentialsZip();
		Out.Chunks.Add(AEWPackaging::EssentialsChunk());
		Out.Labels.Add(AEWOwnership::NormalizeLabel(AEWPackaging::Settings()->DataTablesLabel));		// owner of Essentials' own rows
		TArray<AEWOwnership::FRowOwner> Rows;
		TArray<AEWOwnership::FModInfo> Mods;
		AEWOwnership::Collect(Rows, &Mods);
		for (const AEWOwnership::FModInfo& M : Mods)
		{
			if (AEWPackaging::IsEssentialLabel(M.Label) || M.Chunk == AEWPackaging::EssentialsChunk())
			{
				Out.Labels.AddUnique(M.Label);
				Out.Mods.AddUnique(M.Name);
			}
		}
		for (const AEWOwnership::FRowOwner& R : Rows)
		{
			const bool bShared = R.How == AEWOwnership::EHow::Shared;
			if (bShared || Out.Labels.Contains(R.Owner))
			{
				Out.Rows.FindOrAdd(R.Table).Add(R.Row);
				++(bShared ? Out.Shared : Out.Owned);
			}
		}
	}

	bool Start(const TArray<FUnit>& InUnits, const FString& PackageFolder, TArray<FString>& Log, bool bEssentialsOnly)
	{
		if (GRun.IsValid())
		{
			Log.Add(TEXT("A standalone run is already going."));
			return false;
		}
		if (GEditor && GEditor->PlayWorld)
		{
			Log.Add(TEXT("Stop Play In Editor first."));
			return false;
		}
		const TArray<FUnit> Units = bEssentialsOnly ? TArray<FUnit>() : InUnits;
		if (Units.Num() == 0 && !bEssentialsOnly)
		{
			Log.Add(TEXT("No mod labels with a chunk ID are ticked for cooking."));
			return false;
		}
		if (FPaths::FileExists(MarkerPath()))
		{
			Log.Add(TEXT("A previous standalone run didn't finish, and its backup is still in ") + WorkDir()
				+ TEXT(". Restart the editor so the original tables are put back, then try again."));
			return false;
		}
		AEWPackaging::MergeOldTableLabels(&Log);
		AEWTables::MoveArenaSwaps();
		TArray<UPackage*> Changed;
		AEWPackaging::ApplyEssentialLabels(Changed, &Log);
		if (Changed.Num() > 0)
		{
			UEditorLoadingAndSavingUtils::SavePackages(Changed, false);
		}
		if (!FEditorFileUtils::SaveDirtyPackages(true, true, true, false, false, false))
		{
			return false;
		}

		TUniquePtr<FRun> Run = MakeUnique<FRun>();
		Run->Units = Units;
		Run->PackageFolder = PackageFolder;
		if (bEssentialsOnly)
		{
			GetEssentials(Run->Essentials);
			FPass Pass;
			Pass.bTables = true;
			Pass.bEssentials = true;
			Run->Passes.Add(Pass);
		}
		else
		{
			FPass NoTables;
			for (int32 i = 0; i < Units.Num(); ++i)
			{
				if (Units[i].Owned == 0)
				{
					NoTables.Units.Add(i);
				}
			}
			if (NoTables.Units.Num() > 0)
			{
				Run->Passes.Add(NoTables);
			}
			for (int32 i = 0; i < Units.Num(); ++i)
			{
				if (Units[i].Owned > 0)
				{
					FPass Pass;
					Pass.Units.Add(i);
					Pass.bTables = true;
					Run->Passes.Add(Pass);
				}
			}
		}

		TArray<UDataTable*> Tables;
		AEWOwnership::GetModTables(Tables);
		for (UDataTable* Table : Tables)
		{
			// only the _New tables with rows are trimmed, saved and restored: an empty one never ends up in a pack
			const UScriptStruct* Struct = Table->GetRowStruct();
			if (!Struct || Table->GetRowMap().Num() == 0)
			{
				continue;
			}
			FTableSnap& Snap = Run->Tables.AddDefaulted_GetRef();
			Snap.Table.Reset(Table);
			Snap.Path = Table->GetPathName();
			for (const TPair<FName, uint8*>& Row : Table->GetRowMap())
			{
				Snap.Names.Add(Row.Key);
				Snap.Rows.Add(MakeShared<AEWTables::FRowBuffer>(Struct, Row.Value));
			}
		}
		if (bEssentialsOnly)
		{
			CollectComposites(*Run);		// cooked only in Essentials_P: refreshed once their _New tables are trimmed
		}

		TArray<AEWOwnership::FModInfo> Mods;
		AEWOwnership::GetMods(Mods);
		for (const AEWOwnership::FModInfo& M : Mods)
		{
			const FString Object = M.Label + TEXT(".") + FPackageName::GetShortName(M.Label);
			if (UPrimaryAssetLabel* Label = LoadObject<UPrimaryAssetLabel>(nullptr, *Object, nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				FLabelSnap& Snap = Run->Labels.AddDefaulted_GetRef();
				Snap.Label.Reset(Label);
				Snap.Package = M.Label;
				Snap.Rule = Label->Rules.CookRule;
			}
		}
		const FString TableLabel = AEWOwnership::NormalizeLabel(AEWPackaging::Settings()->DataTablesLabel);
		if (!TableLabel.IsEmpty())
		{
			const FString Object = TableLabel + TEXT(".") + FPackageName::GetShortName(TableLabel);
			if (UPrimaryAssetLabel* Label = LoadObject<UPrimaryAssetLabel>(nullptr, *Object, nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				FLabelSnap& Snap = Run->Labels.AddDefaulted_GetRef();
				Snap.Label.Reset(Label);
				Snap.Package = TableLabel;
				Snap.Rule = Label->Rules.CookRule;
				Snap.bTables = true;
				for (const TSoftObjectPtr<UObject>& Soft : Label->ExplicitAssets)
				{
					const UObject* Asset = Soft.LoadSynchronous();
					if (Asset && !Asset->IsA<UDataTable>())
					{
						Run->LabelExtras.AddUnique(Soft);
					}
				}
			}
		}

		CollectEnums(*Run, bEssentialsOnly);
		if (!WriteBackup(RunPackages(*Run), Log))
		{
			DeleteBackup();
			return false;
		}

		int32 Rows = 0;
		for (const FTableSnap& Snap : Run->Tables)
		{
			Rows += Snap.Names.Num();
		}
		Run->Log.Add(FString::Printf(TEXT("%d mod(s) in %d cook(s); %d _New table(s) with %d row(s); %d composite(s); %d label(s). Backup: %s"),
			Run->Units.Num(), Run->Passes.Num(), Run->Tables.Num(), Rows, Run->Composites.Num(), Run->Labels.Num(), *BackupDir()));

		GRun = MoveTemp(Run);
		if (!GTicker.IsValid())
		{
			GTicker = FTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&TickRun), 2.f);
		}
		Notify(bEssentialsOnly ? FString::Printf(TEXT("Packaging %s. Don't edit tables or labels until it finishes."), *AEWPackaging::EssentialsPak())
			: FString::Printf(TEXT("Packaging %d mod(s) in %d cook(s). Don't edit tables or labels until it finishes."), GRun->Units.Num(), GRun->Passes.Num()),
			SNotificationItem::CS_Pending, 10.f);
		BeginStep();
		return true;
	}

	bool IsRunning()
	{
		return GRun.IsValid();
	}

	void Stop()
	{
		if (GRun.IsValid())
		{
			GRun->bStopRequested = true;
		}
	}

	FText Status()
	{
		if (!GRun.IsValid())
		{
			return FText::GetEmpty();
		}
		const FRun& Run = *GRun;
		const FString Name = Run.Passes.IsValidIndex(Run.Index) ? PassName(Run, Run.Passes[Run.Index]) : FString();
		return FText::FromString(FString::Printf(TEXT("Packaging %d/%d: %s%s"), Run.Index + 1, Run.Passes.Num(), *Name,
			Run.bStopRequested ? TEXT(" (stopping)") : (Run.bWaiting ? TEXT(" (packaging)") : TEXT(""))));
	}

	FDateTime HandledUatStamp()
	{
		return GHandled;
	}

	int32 RecoverInterruptedRun(TArray<FString>& Log)
	{
		if (GRun.IsValid())
		{
			return 0;
		}
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *MarkerPath()))
		{
			return 0;
		}
		TSharedPtr<FJsonObject> Root;
		const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid() || !Root->TryGetArrayField(TEXT("entries"), Entries))
		{
			Log.Add(TEXT("warning: could not read ") + MarkerPath());
			return -1;
		}
		struct FEntry
		{
			FString Package;
			FString File;
			FString Backup;
		};
		TArray<FEntry> List;
		TArray<FString> Loaded;
		for (const TSharedPtr<FJsonValue>& Value : *Entries)
		{
			const TSharedPtr<FJsonObject>* Obj = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Obj))
			{
				continue;
			}
			FEntry& E = List.AddDefaulted_GetRef();
			(*Obj)->TryGetStringField(TEXT("package"), E.Package);
			(*Obj)->TryGetStringField(TEXT("file"), E.File);
			(*Obj)->TryGetStringField(TEXT("backup"), E.Backup);
			if (FindObject<UPackage>(nullptr, *E.Package))
			{
				Loaded.AddUnique(E.Package);
			}
		}
		if (Loaded.Num() > 0)
		{
			Log.Add(TEXT("A standalone run didn't finish, but these packages are already loaded, so their originals can't be put back now:"));
			for (const FString& P : Loaded)
			{
				Log.Add(TEXT("    ") + P);
			}
			Log.Add(TEXT("Close the editor without saving them and reopen it. The backup is in ") + BackupDir());
			return -1;
		}
		int32 Restored = 0;
		bool bFailed = false;
		for (const FEntry& E : List)
		{
			if (IFileManager::Get().Copy(*E.File, *E.Backup, true, true) == COPY_OK)
			{
				++Restored;
			}
			else
			{
				bFailed = true;
				Log.Add(TEXT("warning: could not restore ") + E.File + TEXT(" from ") + E.Backup);
			}
		}
		if (!bFailed)
		{
			DeleteBackup();
		}
		Log.Insert(FString::Printf(TEXT("A standalone run didn't finish; %d original table/label file(s) restored."), Restored), 0);
		return Restored;
	}

	void Shutdown()
	{
		if (GTicker.IsValid())
		{
			FTicker::GetCoreTicker().RemoveTicker(GTicker);
			GTicker.Reset();
		}
		GRun.Reset();
	}
}

namespace AEWStandalone
{
	bool PackageEssentials()
	{
		const FText Title = LOCTEXT("EssentialsTitle", "Package Default Essentials");
		if (IsRunning())
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::Format(LOCTEXT("EssentialsBusy", "{0}\n\nWait for it to finish, or stop it from the Package Project panel."), Status()), &Title);
			return false;
		}
		if (GEditor && GEditor->PlayWorld)
		{
			FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("EssentialsPIE", "Stop Play In Editor first."), &Title);
			return false;
		}
		FString Folder;
		if (!AEWPackaging::ChoosePackageFolder(Folder))
		{
			return false;
		}
		TArray<FString> Log;
		if (!Start(TArray<FUnit>(), Folder, Log, true))
		{
			if (Log.Num() > 0)
			{
				FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Join(Log, TEXT("\n"))), &Title);
			}
			return false;
		}
		return true;
	}

	bool PackageAll()
	{
		const FText Title = LOCTEXT("Title", "Package Project");
		if (IsRunning())
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::Format(LOCTEXT("Busy", "{0}\n\nWait for it to finish, or stop it from the Package Project panel."), Status()), &Title);
			return false;
		}
		TArray<FUnit> Units;
		TArray<FString> Unowned;
		GetUnits(Units, &Unowned);
		if (Units.Num() == 0)
		{
			FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("NoMods", "No mod labels with a chunk ID are ticked for cooking."), &Title);
			return false;
		}
		if (Unowned.Num() > 0)
		{
			TArray<FString> Preview = Unowned;
			if (Preview.Num() > 25)
			{
				const int32 More = Preview.Num() - 25;
				Preview.SetNum(25);
				Preview.Add(FString::Printf(TEXT("... and %d more"), More));
			}
			const FText Ask = FText::Format(LOCTEXT("Unowned",
				"{0} row(s) belong to no mod, so they won't be in any mod's tables:\n\n{1}\n\n"
				"Package anyway? Choose No to assign them in Tools > Mod Rows first."),
				FText::AsNumber(Unowned.Num()), FText::FromString(FString::Join(Preview, TEXT("\n"))));
			if (FMessageDialog::Open(EAppMsgType::YesNo, Ask, &Title) != EAppReturnType::Yes)
			{
				AEWOwnership::OpenPanel();
				return false;
			}
		}
		FString Folder;
		if (!AEWPackaging::ChoosePackageFolder(Folder))
		{
			return false;
		}
		TArray<FString> Log;
		if (!Start(Units, Folder, Log))
		{
			if (Log.Num() > 0)
			{
				FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Join(Log, TEXT("\n"))), &Title);
			}
			return false;
		}
		return true;
	}
}

#undef LOCTEXT_NAMESPACE
