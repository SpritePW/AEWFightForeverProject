#include "AEWDummies.h"
#include "AEWPackaging.h"
#include "AEWStandalone.h"
#include "AEWTableUtils.h"

#include "Animation/AnimSequence.h"
#include "AssetRegistryModule.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/CompositeDataTable.h"
#include "Engine/DataTable.h"
#include "Engine/PrimaryAssetLabel.h"
#include "Engine/Texture2D.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Settings/ProjectPackagingSettings.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "AEWDummies"

DEFINE_LOG_CATEGORY_STATIC(LogAEWDummies, Log, All);

namespace AEWDummies
{
	namespace
	{
		struct FAsset
		{
			FString Package;
			FString Class;
			FString Parent;		// class path, blueprints only
		};

		struct FLink
		{
			FString Row;
			FString Path;		// "Field", "Struct.Field" or "Array[2].Field"
			FString Target;		// object path
		};

		struct FTableLinks
		{
			FString Package;
			TArray<FLink> Links;
			TArray<FLink> Lists;	// lists that got lost; Target is their text
		};

		TSet<FName> GDummies;
		bool bDummiesRead = false;

		FString ListPath()
		{
			return FPaths::ProjectConfigDir() / TEXT("AEWDummyAssets.txt");
		}

		// The blueprint being made. Still there on the next run = the editor crashed on it.
		FString MarkerPath()
		{
			return FPaths::ProjectSavedDir() / TEXT("AEWDummyInProgress.txt");
		}

		const TSet<FName>& Dummies()
		{
			if (!bDummiesRead)
			{
				bDummiesRead = true;
				TArray<FString> Lines;
				FFileHelper::LoadFileToStringArray(Lines, *ListPath());
				for (const FString& Line : Lines)
				{
					const FString Name = Line.TrimStartAndEnd();
					if (Name.StartsWith(TEXT("/")))
					{
						GDummies.Add(FName(*Name));
					}
				}
			}
			return GDummies;
		}

		bool SaveList()
		{
			TArray<FString> Lines;
			for (const FName Name : Dummies())
			{
				Lines.Add(Name.ToString());
			}
			Lines.Sort();
			return FFileHelper::SaveStringArrayToFile(Lines, *ListPath(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}

		bool ReadData(TArray<FAsset>& Assets, TArray<FTableLinks>& Tables, FString& Error)
		{
			const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("AEWModdingTools"));
			const FString File = Plugin.IsValid() ? Plugin->GetBaseDir() / TEXT("Resources/GameTableLinks.json") : FString();
			FString Text;
			TSharedPtr<FJsonObject> Root;
			if (File.IsEmpty() || !FFileHelper::LoadFileToString(Text, *File) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
			{
				Error = TEXT("Could not read ") + File;
				return false;
			}
			for (const auto& Kind : Root->GetObjectField(TEXT("assets"))->Values)
			{
				FString Class = Kind.Key;
				FString Parent;
				Kind.Key.Split(TEXT("|"), &Class, &Parent);
				for (const auto& Folder : Kind.Value->AsObject()->Values)
				{
					for (const TSharedPtr<FJsonValue>& Name : Folder.Value->AsArray())
					{
						Assets.Add(FAsset{ Folder.Key / Name->AsString(), Class, Parent });
					}
				}
			}
			for (const auto& Table : Root->GetObjectField(TEXT("links"))->Values)
			{
				FTableLinks& Entry = Tables.AddDefaulted_GetRef();
				Entry.Package = Table.Key;
				for (const TSharedPtr<FJsonValue>& Value : Table.Value->AsArray())
				{
					const TArray<TSharedPtr<FJsonValue>>& Parts = Value->AsArray();
					if (Parts.Num() == 3)
					{
						Entry.Links.Add(FLink{ Parts[0]->AsString(), Parts[1]->AsString(), Parts[2]->AsString() });
					}
				}
			}
			const TSharedPtr<FJsonObject>* Lists = nullptr;
			if (Root->TryGetObjectField(TEXT("values"), Lists))
			{
				for (const auto& Table : (*Lists)->Values)
				{
					FTableLinks* Entry = Tables.FindByPredicate([&Table](const FTableLinks& T) { return T.Package == Table.Key; });
					if (!Entry)
					{
						Entry = &Tables.AddDefaulted_GetRef();
						Entry->Package = Table.Key;
					}
					for (const TSharedPtr<FJsonValue>& Value : Table.Value->AsArray())
					{
						const TArray<TSharedPtr<FJsonValue>>& Parts = Value->AsArray();
						if (Parts.Num() == 3)
						{
							Entry->Lists.Add(FLink{ Parts[0]->AsString(), Parts[1]->AsString(), Parts[2]->AsString() });
						}
					}
				}
			}
			return true;
		}

		bool SaveAsset(UObject* Asset)
		{
			UPackage* Package = Asset->GetOutermost();
			Package->MarkPackageDirty();
			const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
			return UPackage::SavePackage(Package, Asset, RF_Public | RF_Standalone, *File, GError, nullptr, false, true, SAVE_NoError, nullptr, FDateTime::MinValue(), false);
		}

		// One empty frame: the engine shows a load error for every animation without any. Returns false when it already has one.
		bool GiveFrame(UAnimSequence* Sequence)
		{
			FIntProperty* Frames = FindFProperty<FIntProperty>(UAnimSequence::StaticClass(), TEXT("NumFrames"));
			if (!Frames || Frames->GetPropertyValue_InContainer(Sequence) != 0)
			{
				return false;
			}
			Frames->SetPropertyValue_InContainer(Sequence, 1);
			Sequence->SequenceLength = MINIMUM_ANIMATION_LENGTH;
			return true;
		}

		UObject* MakeDummy(const FAsset& Asset, FString& Error)
		{
			const FName Name(*FPackageName::GetShortName(Asset.Package));
			if (!Asset.Parent.IsEmpty())
			{
				UClass* Parent = LoadObject<UClass>(nullptr, *Asset.Parent);
				if (!Parent)
				{
					Error = TEXT("no parent class ") + Asset.Parent;
					return nullptr;
				}
				UClass* BlueprintClass = UBlueprint::StaticClass();
				UClass* GeneratedClass = UBlueprintGeneratedClass::StaticClass();
				if (Asset.Class == TEXT("Widget"))
				{
					BlueprintClass = FindObject<UClass>(ANY_PACKAGE, TEXT("WidgetBlueprint"));
					GeneratedClass = FindObject<UClass>(ANY_PACKAGE, TEXT("WidgetBlueprintGeneratedClass"));
				}
				if (!BlueprintClass || !GeneratedClass)
				{
					Error = TEXT("no widget blueprint class");
					return nullptr;
				}
				UObject* Blueprint = FKismetEditorUtilities::CreateBlueprint(Parent, CreatePackage(*Asset.Package), Name, BPTYPE_Normal, BlueprintClass, GeneratedClass);
				if (!Blueprint)
				{
					Error = TEXT("the blueprint could not be made");
				}
				return Blueprint;
			}

			UClass* Class = FindObject<UClass>(ANY_PACKAGE, *Asset.Class);
			if (!Class)
			{
				Error = TEXT("no class ") + Asset.Class;
				return nullptr;
			}
			UObject* Object = NewObject<UObject>(CreatePackage(*Asset.Package), Class, Name, RF_Public | RF_Standalone);
			if (UTexture2D* Texture = Cast<UTexture2D>(Object))
			{
				TArray<uint8> Pixels;
				Pixels.Init(128, 4 * 4 * 4);
				Texture->Source.Init(4, 4, 1, 1, TSF_BGRA8, Pixels.GetData());
				Texture->PostEditChange();
			}
			else if (UAnimSequence* Sequence = Cast<UAnimSequence>(Object))
			{
				GiveFrame(Sequence);
			}
			return Object;
		}

		FProperty* FindRowField(const UStruct* Struct, const FString& Name)
		{
			if (FProperty* Property = FindFProperty<FProperty>(Struct, *Name))
			{
				return Property;
			}
			// user structs: <name>_<number>_<guid>
			FString Short = Name;
			if (!Name.Contains(TEXT("_")))
			{
				return nullptr;
			}
			for (int32 i = 0; i < 2; ++i)
			{
				int32 At = INDEX_NONE;
				if (Short.FindLastChar(TEXT('_'), At))
				{
					Short.LeftInline(At);
				}
			}
			for (TFieldIterator<FProperty> It(Struct); It; ++It)
			{
				if (Struct->GetAuthoredNameForField(*It) == Short)
				{
					return *It;
				}
			}
			return nullptr;
		}

		enum class ELink : uint8 { Set, Kept, NoField, NoTarget };

		// Only fills empty links.
		ELink Restore(const UStruct* Struct, uint8* Data, const FString& Path, const FString& Target)
		{
			FString Head = Path;
			FString Rest;
			Path.Split(TEXT("."), &Head, &Rest);
			int32 Index = INDEX_NONE;
			int32 Bracket = INDEX_NONE;
			if (Head.FindChar(TEXT('['), Bracket))
			{
				Index = FCString::Atoi(*Head.Mid(Bracket + 1));
				Head.LeftInline(Bracket);
			}
			FProperty* Property = FindRowField(Struct, Head);
			if (!Property)
			{
				return ELink::NoField;
			}
			uint8* Value = Property->ContainerPtrToValuePtr<uint8>(Data);
			if (const FArrayProperty* Array = CastField<FArrayProperty>(Property))
			{
				FScriptArrayHelper Helper(Array, Value);
				if (!Helper.IsValidIndex(Index))
				{
					return ELink::NoField;
				}
				Value = Helper.GetRawPtr(Index);
				Property = Array->Inner;
			}
			if (const FStructProperty* Inner = CastField<FStructProperty>(Property))
			{
				return Rest.IsEmpty() ? ELink::NoField : Restore(Inner->Struct, Value, Rest, Target);
			}
			const FObjectProperty* Link = CastField<FObjectProperty>(Property);
			if (!Link || !Rest.IsEmpty())
			{
				return ELink::NoField;
			}
			if (Link->GetObjectPropertyValue(Value))
			{
				return ELink::Kept;
			}
			UObject* Object = StaticLoadObject(UObject::StaticClass(), nullptr, *Target, nullptr, LOAD_NoWarn | LOAD_Quiet);
			const FClassProperty* ClassLink = CastField<FClassProperty>(Property);
			if (!Object || !Object->IsA(Link->PropertyClass) || (ClassLink && ClassLink->MetaClass && !CastChecked<UClass>(Object)->IsChildOf(ClassLink->MetaClass)))
			{
				return ELink::NoTarget;
			}
			Link->SetObjectPropertyValue(Value, Object);
			return ELink::Set;
		}

		void CreateMissing(const TArray<FAsset>& Assets, TArray<FString>& Log)
		{
			TSet<FString> Skip;
			TArray<FString> Crashed;
			if (FFileHelper::LoadFileToStringArray(Crashed, *MarkerPath()))
			{
				Skip.Append(Crashed);
			}
			TMap<FString, int32> Made;
			TArray<FString> Failed;
			int32 Repaired = 0;
			FScopedSlowTask Progress(Assets.Num(), LOCTEXT("Creating", "Creating dummy assets..."));
			Progress.MakeDialog(true);
			// Blueprints last: everything else is on disk by then.
			for (int32 Pass = 0; Pass < 2 && !Progress.ShouldCancel(); ++Pass)
			{
				for (const FAsset& Asset : Assets)
				{
					const bool bBlueprint = !Asset.Parent.IsEmpty();
					if (bBlueprint != (Pass == 1))
					{
						continue;
					}
					Progress.EnterProgressFrame(1.f);
					if (Progress.ShouldCancel())
					{
						Log.Add(TEXT("Stopped. Run it again to finish."));
						break;
					}
					if (FPackageName::DoesPackageExist(Asset.Package))
					{
						if (Asset.Class == TEXT("AnimSequence") && IsDummy(Asset.Package))
						{
							UAnimSequence* Sequence = LoadObject<UAnimSequence>(nullptr, *(Asset.Package + TEXT(".") + FPackageName::GetShortName(Asset.Package)));
							if (Sequence && GiveFrame(Sequence) && SaveAsset(Sequence))
							{
								++Repaired;
							}
						}
						continue;
					}
					if (Skip.Contains(Asset.Package))
					{
						Failed.Add(Asset.Package + TEXT(": skipped, the editor crashed on it last time"));
						continue;
					}
					if (bBlueprint)
					{
						TArray<FString> Marker = Crashed;
						Marker.Add(Asset.Package);
						FFileHelper::SaveStringArrayToFile(Marker, *MarkerPath());
					}
					FString Error;
					UObject* Object = MakeDummy(Asset, Error);
					if (Object)
					{
						FAssetRegistryModule::AssetCreated(Object);
						if (SaveAsset(Object))
						{
							GDummies.Add(FName(*Asset.Package));
							++Made.FindOrAdd(Asset.Class);
						}
						else
						{
							Error = TEXT("could not be saved");
						}
					}
					if (bBlueprint)
					{
						if (Crashed.Num() > 0)
						{
							FFileHelper::SaveStringArrayToFile(Crashed, *MarkerPath());
						}
						else
						{
							IFileManager::Get().Delete(*MarkerPath());
						}
					}
					if (!Error.IsEmpty())
					{
						Failed.Add(Asset.Package + TEXT(": ") + Error);
					}
				}
				if (!SaveList())
				{
					Log.Add(TEXT("error: could not write ") + ListPath());
				}
			}
			int32 Total = 0;
			for (const TPair<FString, int32>& Kind : Made)
			{
				Total += Kind.Value;
			}
			Log.Add(FString::Printf(TEXT("Dummy assets created: %d"), Total));
			for (const TPair<FString, int32>& Kind : Made)
			{
				Log.Add(FString::Printf(TEXT("    %s: %d"), *Kind.Key, Kind.Value));
			}
			if (Repaired > 0)
			{
				Log.Add(FString::Printf(TEXT("Dummy animations repaired: %d"), Repaired));
			}
			if (Failed.Num() > 0)
			{
				Log.Add(FString::Printf(TEXT("Not created: %d"), Failed.Num()));
				for (int32 i = 0; i < Failed.Num(); ++i)
				{
					UE_LOG(LogAEWDummies, Warning, TEXT("%s"), *Failed[i]);
					if (i < 15)
					{
						Log.Add(TEXT("    ") + Failed[i]);
					}
				}
			}
		}

		void RestoreLinks(const TArray<FTableLinks>& Tables, TArray<FString>& Log)
		{
			TArray<UPackage*> ToSave;
			TArray<FString> Fixed;
			int32 Left = 0;
			FScopedSlowTask Progress(Tables.Num(), LOCTEXT("Restoring", "Putting the links back..."));
			Progress.MakeDialog();
			for (const FTableLinks& Entry : Tables)
			{
				Progress.EnterProgressFrame(1.f);
				if (!FPackageName::DoesPackageExist(Entry.Package))
				{
					continue;
				}
				UDataTable* Table = LoadObject<UDataTable>(nullptr, *(Entry.Package + TEXT(".") + FPackageName::GetShortName(Entry.Package)));
				if (!Table || !Table->GetRowStruct() || Cast<UCompositeDataTable>(Table) || Table->GetOutermost()->HasAnyPackageFlags(PKG_FilterEditorOnly))
				{
					continue;
				}
				int32 Set = 0;
				for (const FLink& Link : Entry.Links)
				{
					uint8* const* Row = Table->GetRowMap().Find(FName(*Link.Row));
					if (!Row)
					{
						continue;	// row deleted in this project
					}
					const ELink Result = Restore(Table->GetRowStruct(), *Row, Link.Path, Link.Target);
					if (Result == ELink::Set)
					{
						++Set;
					}
					else if (Result != ELink::Kept)
					{
						++Left;
						UE_LOG(LogAEWDummies, Warning, TEXT("%s, row %s, %s: %s %s"), *Table->GetName(), *Link.Row, *Link.Path,
							Result == ELink::NoField ? TEXT("no such field for") : TEXT("not found or wrong type:"), *Link.Target);
					}
				}
				for (const FLink& List : Entry.Lists)
				{
					uint8* const* Row = Table->GetRowMap().Find(FName(*List.Row));
					const FArrayProperty* Array = Row ? CastField<FArrayProperty>(FindRowField(Table->GetRowStruct(), List.Path)) : nullptr;
					if (!Array)
					{
						continue;
					}
					uint8* Value = Array->ContainerPtrToValuePtr<uint8>(*Row);
					if (FScriptArrayHelper(Array, Value).Num() == 0 && Array->ImportText(*List.Target, Value, PPF_None, nullptr))
					{
						++Set;
					}
				}
				if (Set > 0)
				{
					Table->Modify();
					Table->MarkPackageDirty();
					Table->HandleDataTableChanged();
					ToSave.Add(Table->GetOutermost());
					Fixed.Add(FString::Printf(TEXT("    %s: %d"), *Table->GetName(), Set));
				}
			}
			const bool bSaved = ToSave.Num() == 0 || UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
			Log.Add(FString());
			Log.Add(FString::Printf(TEXT("Tables with links put back: %d"), Fixed.Num()));
			Log.Append(Fixed);
			if (!bSaved)
			{
				Log.Add(TEXT("error: not every table could be saved."));
			}
			if (Left > 0)
			{
				Log.Add(FString::Printf(TEXT("Links that could not be put back: %d (see LogAEWDummies)"), Left));
			}
		}
	}

	bool IsDummy(const FString& PackageName)
	{
		return Dummies().Contains(FName(*PackageName));
	}

	void Register(const FString& PackageName)
	{
		if (!IsDummy(PackageName))
		{
			GDummies.Add(FName(*PackageName));
			SaveList();
		}
	}

	// Everything that lands in a mod's chunk without being listed: folders of labels, and what recursive labels depend on.
	static void CollectPulled(const TArray<FAssetData>& Labels, TSet<FName>& Out)
	{
		IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		TArray<FName> Queue;
		for (const FAssetData& Data : Labels)
		{
			const UPrimaryAssetLabel* Label = Cast<UPrimaryAssetLabel>(Data.GetAsset());
			if (!Label || Label->Rules.CookRule == EPrimaryAssetCookRule::NeverCook || Label->Rules.CookRule == EPrimaryAssetCookRule::DevelopmentCook)
			{
				continue;
			}
			TArray<FName> Start;
			if (Label->bLabelAssetsInMyDirectory)
			{
				TArray<FAssetData> InFolder;
				AR.GetAssetsByPath(FName(*FPackageName::GetLongPackagePath(Data.PackageName.ToString())), InFolder, true);
				for (const FAssetData& Asset : InFolder)
				{
					Start.Add(Asset.PackageName);
				}
			}
			if (Label->Rules.bApplyRecursively)
			{
				for (const TSoftObjectPtr<UObject>& Asset : Label->ExplicitAssets)
				{
					Start.Add(FName(*Asset.ToSoftObjectPath().GetLongPackageName()));
				}
				Queue.Append(Start);
			}
			Out.Append(Start);
		}
		TSet<FName> Seen(Queue);
		while (Queue.Num() > 0)
		{
			TArray<FName> Uses;
			AR.GetDependencies(Queue.Pop(false), Uses, UE::AssetRegistry::EDependencyCategory::Package);
			for (const FName Use : Uses)
			{
				bool bSeen = false;
				Seen.Add(Use, &bSeen);
				if (!bSeen && Use.ToString().StartsWith(TEXT("/Game/")))
				{
					Out.Add(Use);
					Queue.Add(Use);
				}
			}
		}
	}

	void FindCookable(TArray<FString>& Out)
	{
		if (Dummies().Num() == 0)
		{
			return;
		}
		TArray<FString> Never;
		for (const FDirectoryPath& Dir : GetDefault<UProjectPackagingSettings>()->DirectoriesToNeverCook)
		{
			FString Path = Dir.Path;
			Path.RemoveFromEnd(TEXT("/"));
			Never.Add(Path + TEXT("/"));
		}
		// A dummy someone labelled has been replaced with a real asset.
		TSet<FName> Labelled;
		TArray<FAssetData> Labels;
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get().GetAssetsByClass(UPrimaryAssetLabel::StaticClass()->GetFName(), Labels, true);
		for (const FAssetData& Data : Labels)
		{
			if (const UPrimaryAssetLabel* Label = Cast<UPrimaryAssetLabel>(Data.GetAsset()))
			{
				for (const TSoftObjectPtr<UObject>& Asset : Label->ExplicitAssets)
				{
					Labelled.Add(FName(*Asset.ToSoftObjectPath().GetLongPackageName()));
				}
			}
		}
		const FString Audio = TEXT("/Game/GameData/Assets/Audio/");
		// PAL_MasterMaterials is between the stand-ins for the game's materials.
		const FString Masters = TEXT("/Game/GameData/Resources/Models/WrestlerData/_Common/Material/");
		TSet<FName> Pulled;
		bool bPulledRead = false;
		TMap<FString, bool> Folders;
		for (const FName Name : Dummies())
		{
			const FString Package = Name.ToString();
			const FString Folder = FPackageName::GetLongPackagePath(Package) + TEXT("/");
			bool* Cooked = Folders.Find(Folder);
			if (!Cooked)
			{
				Cooked = &Folders.Add(Folder, !Never.ContainsByPredicate([&Folder](const FString& N) { return Folder.StartsWith(N); }));
			}
			if (*Cooked && !Labelled.Contains(Name))
			{
				// Sheets of a mod are in the same folders as the sound dummies. A dummy that no label takes along ends up in pakchunk0, which isn't shipped.
				if (Folder.StartsWith(Audio) || Folder == Masters)
				{
					if (!bPulledRead)
					{
						bPulledRead = true;
						CollectPulled(Labels, Pulled);
					}
					if (!Pulled.Contains(Name))
					{
						continue;
					}
				}
				FString File;
				if (FPackageName::DoesPackageExist(Package, nullptr, &File) && !IFileManager::Get().FileExists(*FPaths::ChangeExtension(File, TEXT(".uexp"))))
				{
					Out.Add(Package);
				}
			}
		}
		Out.Sort();
	}

	void FixTableLinks()
	{
		const FText Title = LOCTEXT("Title", "Fix Broken Table Links");
		if (AEWStandalone::IsRunning() || (GEditor && GEditor->PlayWorld))
		{
			FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("Busy", "Wait for packaging or Play In Editor to finish first."), &Title);
			return;
		}
		TArray<FAsset> Assets;
		TArray<FTableLinks> Tables;
		FString Error;
		if (!ReadData(Assets, Tables, Error))
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Error), &Title);
			return;
		}
		int32 Missing = 0;
		for (const FAsset& Asset : Assets)
		{
			Missing += FPackageName::DoesPackageExist(Asset.Package) ? 0 : 1;
		}
		if (FMessageDialog::Open(EAppMsgType::OkCancel, FText::Format(LOCTEXT("Ask",
			"{0} game asset(s) the data tables link to are missing in this project.\n\n"
			"An empty dummy is created for each one and the lost links are put back into the tables. Dummies are never packaged, so in the game the links find the real assets."),
			FText::AsNumber(Missing)), &Title) != EAppReturnType::Ok)
		{
			return;
		}
		Dummies();
		TArray<FString> Log;
		CreateMissing(Assets, Log);
		RestoreLinks(Tables, Log);
		if (const int32 Swaps = AEWTables::MoveArenaSwaps())
		{
			Log.Add(FString::Printf(TEXT("DT_ConvertEntranceCutsceneList: %d row(s) with mod arenas moved from _Original to _New"), Swaps));
		}

		TArray<FString> Cook;
		AEWPackaging::CookOnlyLabelledContent(Cook);
		TArray<FString> Cookable;
		FindCookable(Cookable);
		if (Cookable.Num() > 0)
		{
			Log.Add(FString());
			Log.Add(FString::Printf(TEXT("%d dummy asset(s) are in a folder with labelled assets. Packaging won't start until those labelled assets are in a folder of their own:"), Cookable.Num()));
			for (int32 i = 0; i < Cookable.Num() && i < 10; ++i)
			{
				Log.Add(TEXT("    ") + Cookable[i]);
			}
		}
		if (Missing > 0)
		{
			Log.Add(FString());
			Log.Add(TEXT("Restart the editor, so that tables that were already open find the new assets."));
		}
		for (const FString& Line : Log)
		{
			UE_LOG(LogAEWDummies, Display, TEXT("%s"), *Line);
		}
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Join(Log, TEXT("\n"))), &Title);
	}
}

#undef LOCTEXT_NAMESPACE
