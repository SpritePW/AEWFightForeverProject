#include "EntranceMakerCore.h"
#include "EntranceMakerSettings.h"
#include "VictoryRows.h"
#include "AEWDelete.h"
#include "AEWTableUtils.h"
#include "AEWPackaging.h"
#include "AEWOwnership.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetImportTask.h"
#include "AssetToolsModule.h"
#include "Channels/MovieSceneChannel.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Dom/JsonObject.h"
#include "Engine/DataTable.h"
#include "Factories/AnimMontageFactory.h"
#include "Factories/FbxAnimSequenceImportData.h"
#include "Factories/FbxFactory.h"
#include "Factories/FbxImportUI.h"
#include "FileHelpers.h"
#include "IAssetTools.h"
#include "LevelSequence.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneTrack.h"
#include "ScopedTransaction.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tracks/MovieSceneEventTrack.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include <initializer_list>

DEFINE_LOG_CATEGORY(LogAEWEntranceMaker);

#define LOCTEXT_NAMESPACE "AEWEntranceMaker"

namespace
{
	using AEWTables::FRowBuffer;
	using AEWTables::GetAsText;
	using AEWTables::GetInt;
	using AEWTables::SetByText;
	using AEWPaths::ObjectPath;

	struct FFieldValue
	{
		const TCHAR* Key;
		FString Value;
	};

	const TCHAR* const OffsetKey = TEXT("AEWEntranceOffset");
	const TCHAR* const ThirdEnding = TEXT("_Third");
	const TCHAR* const TagFields[] = { TEXT("MontagePathTag01"), TEXT("MontagePathTag02") };

	const UEntranceMakerSettings* Settings()
	{
		return GetDefault<UEntranceMakerSettings>();
	}

	TArray<const UDataTable*> Sources(std::initializer_list<const UDataTable*> Tables)
	{
		TArray<const UDataTable*> Out;
		for (const UDataTable* Table : Tables)
		{
			if (Table)
			{
				AEWTables::GetSourceTables(Table, Out);
			}
		}
		return Out;
	}

	bool RowNameAsInt(FName Name, int64& Out)
	{
		const FString S = Name.ToString();
		if (S.IsEmpty() || !S.IsNumeric() || S.Contains(TEXT(".")) || S.Contains(TEXT("-")))
		{
			return false;
		}
		Out = FCString::Atoi64(*S);
		return true;
	}

	bool ParseVector(const FString& Text, FVector& Out)
	{
		return Out.InitFromString(Text);
	}

	const uint8* FindEntranceTemplate(const FEntranceMakerTables& Tables, EEntranceKind Kind, FName& OutRow)
	{
		const TCHAR* const Type = Kind == EEntranceKind::Single ? TEXT("SingleNormal") : TEXT("TagNormal");
		const FName Wanted = Settings()->EntranceTemplateRow;
		for (const UDataTable* Table : Sources({ Tables.BaseEntrance, Tables.Entrance }))
		{
			if (!Wanted.IsNone())
			{
				const uint8* Row = Table->FindRowUnchecked(Wanted);
				if (Row && GetAsText(Table->GetRowStruct(), Row, TEXT("AnimationType")).Contains(Type))
				{
					OutRow = Wanted;
					return Row;
				}
			}
		}
		for (const UDataTable* Table : Sources({ Tables.BaseEntrance }))
		{
			const UScriptStruct* Struct = Table->GetRowStruct();
			for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
			{
				if (!GetAsText(Struct, Pair.Value, TEXT("AnimationType")).Contains(Type))
				{
					continue;
				}
				FVector Loc;
				if (ParseVector(GetAsText(Struct, Pair.Value, TEXT("Location")), Loc) && FMath::Abs(Loc.X - 2437.f) < 1.f)
				{
					OutRow = Pair.Key;
					return Pair.Value;
				}
			}
		}
		return nullptr;
	}

	const uint8* FindUnlockTemplate(const FEntranceMakerTables& Tables, FName& OutRow)
	{
		const FName Wanted = Settings()->UnlockTemplateRow;
		const TArray<const UDataTable*> All = Sources({ Tables.BaseUnlock, Tables.Unlock });
		if (!Wanted.IsNone())
		{
			for (const UDataTable* Table : All)
			{
				if (const uint8* Row = Table->FindRowUnchecked(Wanted))
				{
					OutRow = Wanted;
					return Row;
				}
			}
		}
		for (const UDataTable* Table : All)
		{
			const UScriptStruct* Struct = Table->GetRowStruct();
			for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
			{
				if (GetAsText(Struct, Pair.Value, TEXT("UnlockCategory")).EndsWith(TEXT("EntranceMotion")))
				{
					OutRow = Pair.Key;
					return Pair.Value;
				}
			}
		}
		return nullptr;
	}

	bool HasTemplate(const FEntranceRequest& R)
	{
		return !R.TemplateSequence.IsEmpty() && R.TemplateSequence != TEXT("None");
	}

	UAnimSequence* ImportFbx(const FString& File, const FString& Folder, const FString& Name, USkeleton* Skeleton, TArray<FString>& Log)
	{
		UPackage* SkeletonPackage = Skeleton->GetOutermost();
		const bool bWasDirty = SkeletonPackage->IsDirty();

		TStrongObjectPtr<UFbxFactory> Factory(NewObject<UFbxFactory>());
		TStrongObjectPtr<UFbxImportUI> Options(NewObject<UFbxImportUI>());
		Options->bAutomatedImportShouldDetectType = false;
		Options->MeshTypeToImport = FBXIT_Animation;
		Options->OriginalImportType = FBXIT_Animation;
		Options->bImportAsSkeletal = true;
		Options->bImportMesh = false;
		Options->bImportAnimations = true;
		Options->bImportMaterials = false;
		Options->bImportTextures = false;
		Options->bCreatePhysicsAsset = false;
		Options->Skeleton = Skeleton;
		UFbxAnimSequenceImportData* Animation = Options->AnimSequenceImportData;
		Animation->AnimationLength = FBXALIT_ExportedTime;
		Animation->bUseDefaultSampleRate = false;
		Animation->CustomSampleRate = 0;
		Animation->bImportBoneTracks = true;
		Animation->bImportCustomAttribute = false;
		Animation->bRemoveRedundantKeys = false;
		Animation->bPreserveLocalTransform = false;

		TStrongObjectPtr<UAssetImportTask> Task(NewObject<UAssetImportTask>());
		Task->Filename = File;
		Task->DestinationPath = Folder;
		Task->DestinationName = Name;
		Task->bAutomated = true;
		Task->bReplaceExisting = true;
		Task->bSave = false;
		Task->Factory = Factory.Get();
		Task->Options = Options.Get();
		FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().ImportAssetTasks({ Task.Get() });

		UAnimSequence* Anim = nullptr;
		for (const FString& Path : Task->ImportedObjectPaths)
		{
			Anim = Anim ? Anim : Cast<UAnimSequence>(StaticFindObject(UObject::StaticClass(), nullptr, *Path));
		}
		SkeletonPackage->SetDirtyFlag(bWasDirty);
		if (!Anim)
		{
			Log.Add(FString::Printf(TEXT("ERROR: no animation for this skeleton in %s; see the Output Log."), *FPaths::GetCleanFilename(File)));
			return nullptr;
		}
		if (Anim->GetName() != Name)
		{
			Log.Add(FString::Printf(TEXT("warning: the animation was imported as %s."), *Anim->GetName()));
		}
		Anim->bEnableRootMotion = false;
		Anim->bForceRootLock = false;
		Anim->RootMotionRootLock = ERootMotionRootLock::RefPose;
		Anim->PostEditChange();
		Anim->MarkPackageDirty();
		return Anim;
	}

	bool MoveAnimation(UAnimSequence* Anim, const FVector& By)
	{
		const TArray<FTrackToSkeletonMap>& Map = Anim->GetRawTrackToSkeletonMapTable();
		const int32 Track = Map.IndexOfByPredicate([](const FTrackToSkeletonMap& Entry) { return Entry.BoneTreeIndex == 0; });
		if (Track == INDEX_NONE || Anim->GetRawAnimationTrack(Track).PosKeys.Num() == 0)
		{
			return false;
		}
		Anim->Modify();
		const FVector Move = FRotator(0.f, 90.f, 0.f).RotateVector(By);
		for (FVector& Key : Anim->GetRawAnimationTrack(Track).PosKeys)
		{
			Key += Move;
		}
		Anim->PostProcessSequence();
		Anim->PostEditChange();
		Anim->MarkPackageDirty();
		return true;
	}

	bool SetOffset(UAnimSequence* Anim, const FVector& Baked, const FVector& Wanted, TArray<FString>& Log)
	{
		if (!Baked.Equals(Wanted, 0.01f))
		{
			if (!MoveAnimation(Anim, Wanted - Baked))
			{
				Log.Add(FString::Printf(TEXT("ERROR: %s has no Root track, so it can't be moved. Put the offset into the FBX."), *Anim->GetName()));
				return false;
			}
			Log.Add(FString::Printf(TEXT("%s: %.0f ahead, %.0f right"), *Anim->GetName(), Wanted.X, Wanted.Y));
		}
		Anim->GetOutermost()->GetMetaData()->SetValue(Anim, OffsetKey, *Wanted.ToString());
		return true;
	}

	UAnimMontage* MakeMontage(UAnimSequence* Anim, const FString& Folder, const FString& Name, USkeleton* Skeleton, TArray<FString>& Log)
	{
		UAnimMontage* Montage = LoadObject<UAnimMontage>(nullptr, *ObjectPath(Folder / Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Montage)
		{
			UAnimMontageFactory* Factory = NewObject<UAnimMontageFactory>();
			Factory->TargetSkeleton = Skeleton;
			Factory->SourceAnimation = Anim;
			Montage = Cast<UAnimMontage>(FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().CreateAsset(Name, Folder, UAnimMontage::StaticClass(), Factory));
			if (!Montage)
			{
				Log.Add(TEXT("ERROR: could not create ") + Name);
				return nullptr;
			}
			Log.Add(TEXT("created ") + Montage->GetPathName());
		}
		const float Seconds = Anim->SequenceLength;
		Montage->Modify();
		if (Montage->SlotAnimTracks.Num() == 0)
		{
			Montage->AddSlot(FAnimSlotGroup::DefaultSlotName);
		}
		FAnimTrack& Track = Montage->SlotAnimTracks[0].AnimTrack;
		Track.AnimSegments.Reset();
		FAnimSegment Segment;
		Segment.AnimReference = Anim;
		Segment.StartPos = 0.f;
		Segment.AnimStartTime = 0.f;
		Segment.AnimEndTime = Seconds;
		Segment.AnimPlayRate = 1.f;
		Segment.LoopingCount = 1;
		Track.AnimSegments.Add(Segment);
		Montage->SequenceLength = Seconds;
		if (Montage->CompositeSections.Num() > 0)
		{
			Montage->CompositeSections[0].SetTime(0.f);
		}
		Montage->BlendIn.SetBlendTime(0.f);
		Montage->BlendOut.SetBlendTime(0.f);
		Montage->bEnableAutoBlendOut = false;
		Montage->PostEditChange();
		Montage->MarkPackageDirty();
		Log.Add(FString::Printf(TEXT("%s: slot %s, %.2f s, no blend, auto blend out off"), *Name, *Montage->SlotAnimTracks[0].SlotName.ToString(), Seconds));
		return Montage;
	}

	FString PackageOf(const UScriptStruct* Struct, const uint8* Row, const TCHAR* Field)
	{
		const FString Package = FPackageName::ObjectPathToPackageName(AEWTables::GetPath(Struct, Row, Field));
		return Package.StartsWith(TEXT("/")) ? Package : FString();
	}

	void AddThird(const FString& Second, TArray<FString>& Out)
	{
		if (FPackageName::DoesPackageExist(Second + ThirdEnding))
		{
			Out.Add(Second + ThirdEnding);
		}
	}

	void MontagesOf(const UScriptStruct* Struct, const uint8* Row, TArray<FString>& Out)
	{
		Out.Reset();
		const FString Second = PackageOf(Struct, Row, TagFields[1]);
		if (Second.IsEmpty())
		{
			Out.Add(PackageOf(Struct, Row, TEXT("MontagePathSingle")));
			return;
		}
		Out = { PackageOf(Struct, Row, TagFields[0]), Second };
		AddThird(Second, Out);
	}

	bool AssetsOf(const FEntranceMakerTables& Tables, FName Row, FString& Sequence, TArray<FString>& Montages)
	{
		int32 Victory = 0;
		if (VictoryRows::IdOf(Row, Victory))
		{
			FEntranceRequest Unused;
			FVictoryAssets Assets;
			if (!VictoryRows::Read(Tables.Victory, Victory, Unused, Assets))
			{
				return false;
			}
			Sequence = Assets.Sequence;
			Montages = { Assets.Winner };
			if (!Assets.Partner.IsEmpty())
			{
				Montages.Add(Assets.Partner);
				AddThird(Assets.Partner, Montages);
			}
			return true;
		}
		const uint8* Data = Tables.IsUsable() ? Tables.Entrance->FindRowUnchecked(Row) : nullptr;
		if (Data)
		{
			Sequence = PackageOf(Tables.Entrance->GetRowStruct(), Data, TEXT("LevelSequence"));
			MontagesOf(Tables.Entrance->GetRowStruct(), Data, Montages);
		}
		return Data != nullptr;
	}

	FEntranceCameras CamerasOf(const FEntranceRequest& R)
	{
		FEntranceCameras Cameras = R.Cameras;
		Cameras.bInRing = R.bVictory;
		return Cameras;
	}

	FFrameNumber LowerOf(const TRange<FFrameNumber>& Range)
	{
		const TRangeBound<FFrameNumber> B = Range.GetLowerBound();
		if (!B.IsClosed())
		{
			return FFrameNumber(0);
		}
		return B.IsInclusive() ? B.GetValue() : B.GetValue() + 1;
	}

	FFrameNumber UpperOf(const TRange<FFrameNumber>& Range)
	{
		const TRangeBound<FFrameNumber> B = Range.GetUpperBound();
		if (!B.IsClosed())
		{
			return FFrameNumber(0);
		}
		return B.IsExclusive() ? B.GetValue() : B.GetValue() + 1;
	}

	void CollectSections(UMovieScene* MovieScene, TArray<UMovieSceneSection*>& Out, TArray<UMovieSceneSection*>& OutEvents)
	{
		auto AddTrack = [&Out, &OutEvents](UMovieSceneTrack* Track)
		{
			if (!Track)
			{
				return;
			}
			const bool bEvent = Track->IsA<UMovieSceneEventTrack>();
			for (UMovieSceneSection* Section : Track->GetAllSections())
			{
				if (Section)
				{
					Out.Add(Section);
					if (bEvent)
					{
						OutEvents.Add(Section);
					}
				}
			}
		};
		for (UMovieSceneTrack* Track : MovieScene->GetMasterTracks())
		{
			AddTrack(Track);
		}
		AddTrack(MovieScene->GetCameraCutTrack());
		for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
		{
			for (UMovieSceneTrack* Track : Binding.GetTracks())
			{
				AddTrack(Track);
			}
		}
	}

	FFrameNumber Remap(FFrameNumber T, FFrameNumber Start, FFrameNumber OldEnd, FFrameNumber NewEnd, bool bStretch)
	{
		if (bStretch)
		{
			const double OldLen = FMath::Max(1, (OldEnd - Start).Value);
			const double NewLen = (NewEnd - Start).Value;
			return Start + FFrameNumber(FMath::RoundToInt(double((T - Start).Value) * NewLen / OldLen));
		}
		return T >= OldEnd ? T + (NewEnd - OldEnd) : T;
	}
}

FEntranceMakerTables EntranceMaker::LoadTables(TArray<FString>& OutErrors)
{
	const UEntranceMakerSettings* S = Settings();
	FEntranceMakerTables Tables;
	Tables.Entrance = AEWTables::Load(S->EntranceTable);
	Tables.BaseEntrance = AEWTables::Load(S->BaseEntranceTable);
	Tables.Unlock = AEWTables::Load(S->UnlockTable);
	Tables.BaseUnlock = AEWTables::Load(S->BaseUnlockTable);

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
	Check(Tables.Entrance, S->EntranceTable, TEXT("Entrance table"));
	Check(Tables.BaseEntrance, S->BaseEntranceTable, TEXT("Base entrance table"));
	Check(Tables.Unlock, S->UnlockTable, TEXT("Unlock table"));
	Check(Tables.BaseUnlock, S->BaseUnlockTable, TEXT("Base unlock table"));
	Tables.Victory = AEWTables::Load(S->VictoryTable);
	Tables.BaseVictory = AEWTables::Load(S->BaseVictoryTable);
	if (Tables.Victory && !Tables.Victory->GetRowStruct())
	{
		Tables.Victory = nullptr;
	}
	return Tables;
}

void EntranceMaker::SuggestIds(const FEntranceMakerTables& Tables, bool bVictory, int32& OutEntranceID, int32& OutUnlockID)
{
	const UEntranceMakerSettings* S = Settings();
	TSet<int64> UsedEntrances;
	TSet<int64> UsedUnlocks;
	const TArray<const UDataTable*> EntranceSources = Sources({ Tables.BaseEntrance, Tables.Entrance });
	for (const int32 Id : bVictory ? VictoryRows::Ids(Tables.Victory) : TArray<int32>())
	{
		UsedEntrances.Add(Id);
	}
	for (const UDataTable* Table : bVictory ? TArray<const UDataTable*>() : EntranceSources)
	{
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			int64 Value = 0;
			if (RowNameAsInt(Pair.Key, Value))
			{
				UsedEntrances.Add(Value);
			}
		}
	}
	UsedUnlocks.Append(AEWTables::CollectInts(EntranceSources, TEXT("UnlockItemId")));
	UsedUnlocks.Append(AEWTables::CollectInts(Sources({ Tables.BaseUnlock, Tables.Unlock }), TEXT("UniqueID")));
	OutEntranceID = static_cast<int32>(AEWTables::FirstFree(UsedEntrances, S->FirstEntranceID, S->LastEntranceID));
	OutUnlockID = static_cast<int32>(AEWTables::FirstFree(UsedUnlocks, S->FirstUnlockID, S->LastUnlockID));
}

FEntranceSidecar EntranceMaker::ReadSidecar(const FString& FbxFile)
{
	FEntranceSidecar Out;
	const FString JsonFile = FPaths::ChangeExtension(FbxFile, TEXT("json"));
	FString Text;
	if (!FPaths::FileExists(JsonFile) || !FFileHelper::LoadFileToString(Text, *JsonFile))
	{
		return Out;
	}
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return Out;
	}
	double Value = 0.0;
	Out.bValid = true;
	Root->TryGetStringField(TEXT("name"), Out.Name);
	if (Root->TryGetNumberField(TEXT("start_x"), Value)) Out.StartX = float(Value);
	if (Root->TryGetNumberField(TEXT("start_y"), Value)) Out.StartY = float(Value);
	if (Root->TryGetNumberField(TEXT("start_z"), Value)) Out.StartZ = float(Value);
	if (Root->TryGetNumberField(TEXT("yaw"), Value)) Out.Yaw = float(Value);
	if (Root->TryGetNumberField(TEXT("seconds"), Value)) Out.Seconds = float(Value);
	Root->TryGetStringField(TEXT("sections"), Out.Sections);
	return Out;
}

FString EntranceMaker::CleanShortName(const FString& In)
{
	FString Out;
	bool bUpper = true;
	for (const TCHAR C : In)
	{
		if (FChar::IsAlnum(C))
		{
			Out.AppendChar(bUpper ? FChar::ToUpper(C) : C);
			bUpper = false;
		}
		else
		{
			bUpper = true;
		}
	}
	return Out;
}

FString EntranceMaker::Folder(bool bVictory)
{
	FString Root = bVictory ? Settings()->VictoryFolder.Path : Settings()->EntranceFolder.Path;
	if (Root.IsEmpty())
	{
		Root = bVictory ? TEXT("/Game/GameData/Resources/Animations/Cutsene/Victory") : TEXT("/Game/GameData/Resources/Animations/Cutsene/Entranse");
	}
	Root.RemoveFromEnd(TEXT("/"));
	return Root;
}

FName EntranceMaker::RowOf(const FEntranceRequest& R)
{
	return R.bVictory ? VictoryRows::KeyOf(R.EntranceID) : FName(*FString::FromInt(R.EntranceID));
}

FString EntranceMaker::FolderFor(const FEntranceRequest& R)
{
	return FString::Printf(TEXT("%s/000_%05d"), *Folder(R.bVictory), R.EntranceID);
}

FString EntranceMaker::AssetBase(const FEntranceRequest& R, int32 Wrestler)
{
	return FString::Printf(TEXT("000_%05d_%s_%s_%s%s"), R.EntranceID, Wrestler > 0 ? TEXT("B") : TEXT("A"), R.bVictory ? TEXT("Vic") : TEXT("Ent"), *R.ShortName, Wrestler > 1 ? ThirdEnding : TEXT(""));
}

FString EntranceMaker::KindName(EEntranceKind Kind)
{
	return Kind == EEntranceKind::Trios ? TEXT("Trios") : Kind == EEntranceKind::Tag ? TEXT("Tag team") : TEXT("One");
}

FVector EntranceMaker::ReadOffset(const UAnimSequence* Anim)
{
	FVector Offset = FVector::ZeroVector;
	const FString* Text = Anim ? Anim->GetOutermost()->GetMetaData()->FindValue(Anim, OffsetKey) : nullptr;
	if (Text)
	{
		Offset.InitFromString(*Text);
	}
	return Offset;
}

bool FEntranceRequest::HasFiles() const
{
	for (int32 i = 0; i < Wrestlers(); ++i)
	{
		if (!FbxFiles[i].IsEmpty())
		{
			return true;
		}
	}
	return false;
}

void EntranceMaker::Validate(const FEntranceMakerTables& Tables, const FEntranceRequest& R, TArray<FString>& Errors, TArray<FString>& Warnings)
{
	const UEntranceMakerSettings* S = Settings();
	if (!Tables.IsUsable())
	{
		Errors.Add(TEXT("Entrance/unlock tables not loaded. Check Settings."));
		return;
	}
	if (R.bEditing && !R.bOwnNames)
		Errors.Add(TEXT("The assets of this entrance aren't named by this tool, so a new FBX can't replace them. Clear the FBX to save the fields."));
	for (int32 i = 0; i < R.Wrestlers(); ++i)
	{
		const FString Whose = R.Kind == EEntranceKind::Single ? FString() : FString::Printf(TEXT(" of member %d"), i + 1);
		const bool bKeeps = R.bEditing && i <= int32(R.SavedKind);
		if (R.FbxFiles[i].IsEmpty() ? !bKeeps : !FPaths::FileExists(R.FbxFiles[i]))
			Errors.Add(FString::Printf(TEXT("Pick the FBX%s exported by the Blender add-on."), *Whose));
		for (int32 k = 0; k < i; ++k)
		{
			if (!R.FbxFiles[i].IsEmpty() && R.FbxFiles[i] == R.FbxFiles[k] && R.Offsets[i].Equals(R.Offsets[k], 1.f))
				Warnings.Add(FString::Printf(TEXT("Members %d and %d have the same FBX and place, so they walk inside each other. Set an offset."), k + 1, i + 1));
		}
	}
	if (R.ShortName.IsEmpty() || CleanShortName(R.ShortName) != R.ShortName)
		Errors.Add(TEXT("Asset name must be letters and digits only."));
	if (!R.bVictory && R.DisplayName.IsEmpty())
		Warnings.Add(TEXT("Display name is empty: the entrance menu will show a blank name."));
	if (!Cast<USkeleton>(S->Skeleton.TryLoad()))
		Errors.Add(FString::Printf(TEXT("Skeleton not found: %s"), *S->Skeleton.ToString()));

	const FString Folder = FolderFor(R);
	const FString SequencePackage = Folder / (TEXT("LS_") + AssetBase(R));
	const bool bSequenceExists = FPackageName::DoesPackageExist(SequencePackage);
	if (!bSequenceExists && HasTemplate(R) && !Cast<ULevelSequence>(FSoftObjectPath(R.TemplateSequence).TryLoad()))
		Errors.Add(TEXT("The template sequence under Advanced isn't in the project. Clear it to get new cameras and fades."));

	if (R.EntranceID <= 0)
		Errors.Add(TEXT("The ID must be > 0."));
	if (R.bVictory)
	{
		if (!Tables.Victory || !Tables.BaseVictory)
			Errors.Add(TEXT("The victory tables aren't in the project. Check Victory Table and Base Victory Table in Settings."));
		else if (!AEWTables::GetParents(Tables.BaseVictory).Contains(Tables.Victory))
			Errors.Add(FString::Printf(TEXT("%s is not a parent of %s; the game won't see the rows."), *Tables.Victory->GetName(), *Tables.BaseVictory->GetName()));
		if (VictoryRows::TypesFor(R).Num() == 0)
			Errors.Add(TEXT("Tick men or women, and normal or title matches."));
		if (!R.bOverwrite && VictoryRows::RowsOf(Tables.Victory, R.EntranceID).Num() > 0)
			Errors.Add(FString::Printf(TEXT("Celebration %d already exists. Click it in the list to change it, or press Next free under Advanced."), R.EntranceID));
		if (bSequenceExists)
			Warnings.Add(FString::Printf(TEXT("%s exists; it is kept and fitted to the new animation."), *SequencePackage));
		return;
	}
	const FName Row(*FString::FromInt(R.EntranceID));
	const bool bInNew = Tables.Entrance->GetRowMap().Contains(Row);
	bool bVanilla = false;
	for (const UDataTable* Table : Sources({ Tables.BaseEntrance }))
	{
		if (Table != Tables.Entrance && Table->GetRowMap().Contains(Row))
		{
			bVanilla = true;
		}
	}
	if (bVanilla)
		Errors.Add(FString::Printf(TEXT("Entrance %d is a vanilla entrance; pick another ID."), R.EntranceID));
	else if (bInNew && !R.bOverwrite)
		Errors.Add(FString::Printf(TEXT("Entrance %d already exists. Click it in the list to change it, or press Next free under Advanced."), R.EntranceID));
	if (R.EntranceID < S->FirstEntranceID || R.EntranceID > S->LastEntranceID)
		Warnings.Add(FString::Printf(TEXT("Entrance ID %d is outside the mod range %d-%d."), R.EntranceID, S->FirstEntranceID, S->LastEntranceID));

	if (R.UnlockID <= 0)
		Errors.Add(TEXT("Unlock ID must be > 0."));
	TArray<FString> UnlockUsers;
	for (const UDataTable* Table : Sources({ Tables.BaseEntrance, Tables.Entrance }))
	{
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			int64 Value = 0;
			if (Pair.Key != Row && GetInt(Table->GetRowStruct(), Pair.Value, TEXT("UnlockItemId"), Value) && Value == R.UnlockID)
			{
				UnlockUsers.AddUnique(Pair.Key.ToString());
			}
		}
	}
	if (UnlockUsers.Num() > 0)
		Errors.Add(FString::Printf(TEXT("Unlock ID %d is already used by entrance %s."), R.UnlockID, *FString::Join(UnlockUsers, TEXT(", "))));
	const FName UnlockRow = AEWTables::UnlockRowName(R.UnlockID);
	for (const UDataTable* Table : Sources({ Tables.BaseUnlock }))
	{
		if (Table != Tables.Unlock && Table->GetRowMap().Contains(UnlockRow))
		{
			Errors.Add(FString::Printf(TEXT("Unlock ID %d is a vanilla unlock row."), R.UnlockID));
			break;
		}
	}
	if (R.UnlockID < S->FirstUnlockID || R.UnlockID > S->LastUnlockID)
		Warnings.Add(FString::Printf(TEXT("Unlock ID %d is outside the mod range %d-%d."), R.UnlockID, S->FirstUnlockID, S->LastUnlockID));

	if (Tables.BaseEntrance && !AEWTables::GetParents(Tables.BaseEntrance).Contains(Tables.Entrance))
		Errors.Add(FString::Printf(TEXT("%s is not a parent of %s; the game won't see the row."), *Tables.Entrance->GetName(), *Tables.BaseEntrance->GetName()));
	if (Tables.BaseUnlock && !AEWTables::GetParents(Tables.BaseUnlock).Contains(Tables.Unlock))
		Warnings.Add(FString::Printf(TEXT("%s is not a parent of %s; the unlock row would be ignored."), *Tables.Unlock->GetName(), *Tables.BaseUnlock->GetName()));

	FName TemplateRow;
	if (!FindEntranceTemplate(Tables, R.Kind, TemplateRow))
		Warnings.Add(TEXT("No entrance template row found; the new row starts from defaults."));
	if (!FindUnlockTemplate(Tables, TemplateRow))
		Warnings.Add(TEXT("No EntranceMotion unlock row found to copy; the unlock row starts from defaults."));
	if (bSequenceExists)
		Warnings.Add(FString::Printf(TEXT("%s exists; it is kept and fitted to the new animation."), *SequencePackage));
}

FName EntranceMaker::FindEntrance(const FEntranceMakerTables& Tables, FName Package)
{
	if (!Tables.IsUsable())
	{
		return NAME_None;
	}
	FString Wanted = Package.ToString();
	FString Name = FPackageName::GetShortName(Wanted);
	if (Name.RemoveFromStart(TEXT("A_")))
	{
		Wanted = FPackageName::GetLongPackagePath(Wanted) / (TEXT("AM_") + Name);
	}
	const UScriptStruct* Struct = Tables.Entrance->GetRowStruct();
	for (const TPair<FName, uint8*>& Pair : Tables.Entrance->GetRowMap())
	{
		TArray<FString> Used;
		MontagesOf(Struct, Pair.Value, Used);
		if (Used.Contains(Wanted) || PackageOf(Struct, Pair.Value, TEXT("LevelSequence")) == Wanted)
		{
			return Pair.Key;
		}
	}
	for (const int32 Id : VictoryRows::Ids(Tables.Victory))
	{
		FString Sequence;
		TArray<FString> Used;
		if (AssetsOf(Tables, VictoryRows::KeyOf(Id), Sequence, Used) && (Used.Contains(Wanted) || Sequence == Wanted))
		{
			return VictoryRows::KeyOf(Id);
		}
	}
	return NAME_None;
}

bool EntranceMaker::ReadEntrance(const FEntranceMakerTables& Tables, FName Row, FEntranceRequest& R)
{
	int32 Victory = 0;
	if (VictoryRows::IdOf(Row, Victory))
	{
		FVictoryAssets Assets;
		FString Sequence;
		TArray<FString> Used;
		if (!VictoryRows::Read(Tables.Victory, Victory, R, Assets) || !AssetsOf(Tables, Row, Sequence, Used))
		{
			return false;
		}
		R.bVictory = true;
		R.EntranceID = Victory;
		R.UnlockID = 0;
		R.TemplateSequence.Reset();
		for (FString& File : R.FbxFiles)
		{
			File.Reset();
		}
		R.Kind = EEntranceKind(FMath::Clamp(Used.Num() - 1, 0, 2));
		R.SavedKind = R.Kind;
		R.bOverwrite = true;
		R.bEditing = true;
		R.ChunkID = 0;
		const FString Name = FPackageName::GetShortName(Sequence);
		const int32 At = Name.Find(TEXT("_A_Vic_"));
		R.ShortName = At == INDEX_NONE ? FString() : Name.Mid(At + 7);
		R.DisplayName = R.ShortName;
		R.bOwnNames = Sequence == FolderFor(R) / (TEXT("LS_") + AssetBase(R));
		return true;
	}
	const uint8* Data = Tables.IsUsable() ? Tables.Entrance->FindRowUnchecked(Row) : nullptr;
	int64 Id = 0;
	if (!Data || !RowNameAsInt(Row, Id))
	{
		return false;
	}
	const UScriptStruct* Struct = Tables.Entrance->GetRowStruct();
	int64 UnlockId = 0;
	GetInt(Struct, Data, TEXT("UnlockItemId"), UnlockId);
	R.EntranceID = int32(Id);
	R.UnlockID = int32(UnlockId);
	for (FString& File : R.FbxFiles)
	{
		File.Reset();
	}
	TArray<FString> Montages;
	MontagesOf(Struct, Data, Montages);
	R.Kind = EEntranceKind(FMath::Clamp(Montages.Num() - 1, 0, 2));
	R.SavedKind = R.Kind;
	R.bOverwrite = true;
	R.bEditing = true;
	R.ChunkID = 0;
	ParseVector(GetAsText(Struct, Data, TEXT("Location")), R.Location);
	FParse::Value(*GetAsText(Struct, Data, TEXT("Rotation")), TEXT("Yaw="), R.Yaw);
	const FString Sequence = FPackageName::GetShortName(FPackageName::ObjectPathToPackageName(AEWTables::GetPath(Struct, Data, TEXT("LevelSequence"))));
	const int32 Start = Sequence.Find(TEXT("_A_Ent_"));
	R.ShortName = Start == INDEX_NONE ? FString() : Sequence.Mid(Start + 7);
	R.bOwnNames = FPackageName::ObjectPathToPackageName(AEWTables::GetPath(Struct, Data, TEXT("LevelSequence"))) == FolderFor(R) / (TEXT("LS_") + AssetBase(R));
	R.DisplayName.Reset();
	const UScriptStruct* UnlockStruct = Tables.Unlock->GetRowStruct();
	if (const uint8* Unlock = Tables.Unlock->FindRowUnchecked(AEWTables::UnlockRowName(R.UnlockID)))
	{
		R.DisplayName = AEWTables::GetString(UnlockStruct, Unlock, TEXT("DisplayText"));
	}
	return true;
}

TArray<FName> EntranceMaker::MadeEntrances(const FEntranceMakerTables& Tables)
{
	TArray<FName> Out;
	if (Tables.IsUsable())
	{
		Out = Tables.Entrance->GetRowNames().FilterByPredicate([](FName Row) { int64 Id = 0; return RowNameAsInt(Row, Id); });
		for (const int32 Id : VictoryRows::Ids(Tables.Victory))
		{
			Out.Add(VictoryRows::KeyOf(Id));
		}
	}
	return Out;
}

void EntranceMaker::LoadAssets(const FEntranceMakerTables& Tables, FName Row, TArray<UAnimSequence*>& OutAnims, ULevelSequence*& OutSequence)
{
	OutAnims.Reset();
	OutSequence = nullptr;
	FString Sequence;
	TArray<FString> Montages;
	if (!AssetsOf(Tables, Row, Sequence, Montages))
	{
		return;
	}
	OutSequence = Sequence.IsEmpty() ? nullptr : LoadObject<ULevelSequence>(nullptr, *ObjectPath(Sequence), nullptr, LOAD_NoWarn | LOAD_Quiet);
	for (const FString& Package : Montages)
	{
		const UAnimMontage* Montage = Package.IsEmpty() ? nullptr : LoadObject<UAnimMontage>(nullptr, *ObjectPath(Package), nullptr, LOAD_NoWarn | LOAD_Quiet);
		UAnimSequence* Anim = nullptr;
		if (Montage && Montage->SlotAnimTracks.Num() > 0 && Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() > 0)
		{
			Anim = Cast<UAnimSequence>(Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].AnimReference);
		}
		if (!Anim)
		{
			OutAnims.Reset();
			return;
		}
		OutAnims.Add(Anim);
	}
}

namespace
{
	bool SaveAssets(const FEntranceMakerTables& Tables, FName Row, const FEntranceRequest& R, bool bMoved, TArray<UPackage*>& Packages, TArray<FString>& Log)
	{
		TArray<UAnimSequence*> Anims;
		ULevelSequence* Sequence = nullptr;
		EntranceMaker::LoadAssets(Tables, Row, Anims, Sequence);
		bool bShifted = false;
		for (int32 i = 1; i < Anims.Num(); ++i)
		{
			const FVector Baked = EntranceMaker::ReadOffset(Anims[i]);
			if (!Baked.Equals(R.Offsets[i], 0.01f) && SetOffset(Anims[i], Baked, R.Offsets[i], Log))
			{
				bShifted = true;
				Packages.Add(Anims[i]->GetOutermost());
			}
		}
		if (EntranceCameras::Update(Sequence, Anims, R.Location, R.Yaw, CamerasOf(R), bShifted, Log))
		{
			Packages.Add(Sequence->GetOutermost());
		}
		else if (bMoved && !R.Cameras.bKnown)
		{
			Log.Add(TEXT("warning: the wrestler moved but the cameras of the sequence did not. Press New cameras, or move them in Sequencer."));
		}
		if (Settings()->bSaveChangesAutomatically)
		{
			FEditorFileUtils::PromptForCheckoutAndSave(Packages, false, false);
		}
		return Sequence != nullptr;
	}

	bool WriteVictory(const FEntranceMakerTables& Tables, const FEntranceRequest& R, const FVictoryAssets& Assets, const FString& Label, TArray<UPackage*>& Packages, TArray<FString>& Log)
	{
		TArray<FName> Rows;
		if (!VictoryRows::Write(Tables.Victory, R, Assets, Rows, Log))
		{
			return false;
		}
		AEWTables::RefreshComposite(Tables.BaseVictory);
		for (int32 i = 0; i < Rows.Num(); ++i)
		{
			AEWOwnership::SetOwner(Tables.Victory, Rows[i], Label, i == Rows.Num() - 1);
		}
		Packages.Add(Tables.Victory->GetOutermost());
		AEWPackaging::LabelSharedTables({ Tables.Victory, Tables.BaseVictory }, Packages, &Log);
		return true;
	}

	bool SaveVictory(const FEntranceMakerTables& Tables, const FEntranceRequest& R, TArray<FString>& Log)
	{
		FEntranceRequest Old;
		FVictoryAssets Assets;
		if (!VictoryRows::Read(Tables.Victory, R.EntranceID, Old, Assets))
		{
			Log.Add(FString::Printf(TEXT("ERROR: celebration %d isn't in the table any more."), R.EntranceID));
			return false;
		}
		const FScopedTransaction Transaction(LOCTEXT("SaveVictory", "Edit AEW Victory Celebration"));
		TArray<UPackage*> Packages;
		if (!WriteVictory(Tables, R, Assets, EntranceMaker::FolderFor(R) / (TEXT("PAL_") + EntranceMaker::AssetBase(R)), Packages, Log))
		{
			return false;
		}
		SaveAssets(Tables, EntranceMaker::RowOf(R), R, !Old.Location.Equals(R.Location, 0.5f), Packages, Log);
		Log.Add(FString::Printf(TEXT("saved celebration %d %s"), R.EntranceID, *R.ShortName));
		return true;
	}

	bool PlanVictoryDelete(const FEntranceMakerTables& Tables, const FEntranceRequest& R, FAEWDeletePlan& Plan, TArray<FString>& Log)
	{
		Plan.What = FString::Printf(TEXT("victory celebration %d, %s"), R.EntranceID, *R.ShortName);
		Plan.Composites = { Tables.BaseVictory };
		for (const FName Row : VictoryRows::RowsOf(Tables.Victory, R.EntranceID))
		{
			Plan.AddRow(Tables.Victory, Row);
		}
		if (R.bOwnNames)
		{
			Plan.Folder = EntranceMaker::FolderFor(R);
			AEWDelete::AssetsIn(Plan.Folder, Plan.Packages);
		}
		else
		{
			Plan.Notes.Add(TEXT("Its assets aren't in a folder of its own, so they stay."));
		}
		if (AEWDelete::IsEssential(Plan))
		{
			Log.Add(FString::Printf(TEXT("ERROR: celebration %d is part of Essentials, so it isn't deleted."), R.EntranceID));
			return false;
		}
		Plan.UsedBy = AEWDelete::UsersOf(Plan.Packages, { Tables.Victory, Tables.BaseVictory });
		return true;
	}
}

bool EntranceMaker::SaveFields(const FEntranceMakerTables& Tables, const FEntranceRequest& R, TArray<FString>& Log)
{
	if (R.bVictory)
	{
		TArray<FString> Errors;
		TArray<FString> Warnings;
		Validate(Tables, R, Errors, Warnings);
		if (R.bOwnNames && Errors.Num() > 0)
		{
			for (const FString& E : Errors) Log.Add(TEXT("ERROR: ") + E);
			return false;
		}
		return SaveVictory(Tables, R, Log);
	}
	const FName Row(*FString::FromInt(R.EntranceID));
	const uint8* Old = Tables.IsUsable() ? Tables.Entrance->FindRowUnchecked(Row) : nullptr;
	if (!Old)
	{
		Log.Add(FString::Printf(TEXT("ERROR: entrance %d isn't in the table any more."), R.EntranceID));
		return false;
	}
	const UScriptStruct* Struct = Tables.Entrance->GetRowStruct();
	FRowBuffer Entrance(Struct, Old);
	FString Error;
	if (!SetByText(Struct, Entrance.Memory, TEXT("Location"), FString::Printf(TEXT("(X=%f,Y=%f,Z=%f)"), R.Location.X, R.Location.Y, R.Location.Z), Error)
		|| !SetByText(Struct, Entrance.Memory, TEXT("Rotation"), FString::Printf(TEXT("(Pitch=0.000000,Yaw=%f,Roll=0.000000)"), R.Yaw), Error))
	{
		Log.Add(TEXT("ERROR: ") + Error);
		return false;
	}
	const FName UnlockRow = AEWTables::UnlockRowName(R.UnlockID);
	const UScriptStruct* UnlockStruct = Tables.Unlock->GetRowStruct();
	const uint8* OldUnlock = Tables.Unlock->FindRowUnchecked(UnlockRow);
	FRowBuffer Unlock(UnlockStruct, OldUnlock);
	if (OldUnlock && !SetByText(UnlockStruct, Unlock.Memory, TEXT("DisplayText"), AEWTables::InvText(R.DisplayName), Error))
	{
		Log.Add(TEXT("ERROR: ") + Error);
		return false;
	}
	const FScopedTransaction Transaction(LOCTEXT("SaveEntrance", "Edit AEW Entrance"));
	FVector OldLocation = FVector::ZeroVector;
	ParseVector(GetAsText(Struct, Old, TEXT("Location")), OldLocation);
	const bool bMoved = !OldLocation.Equals(R.Location, 0.5f);
	AEWTables::ReplaceRow(Tables.Entrance, Row, Entrance);
	TArray<UPackage*> Packages = { Tables.Entrance->GetOutermost() };
	if (OldUnlock)
	{
		AEWTables::ReplaceRow(Tables.Unlock, UnlockRow, Unlock);
		Packages.Add(Tables.Unlock->GetOutermost());
	}
	else
	{
		Log.Add(FString::Printf(TEXT("warning: no unlock row %s, so the menu name wasn't saved."), *UnlockRow.ToString()));
	}
	AEWTables::RefreshComposite(Tables.BaseEntrance);
	AEWTables::RefreshComposite(Tables.BaseUnlock);
	SaveAssets(Tables, Row, R, bMoved, Packages, Log);
	Log.Add(FString::Printf(TEXT("saved entrance %d \"%s\" (Location %.0f, %.0f, %.0f, yaw %.0f)"), R.EntranceID, *R.DisplayName, R.Location.X, R.Location.Y, R.Location.Z, R.Yaw));
	return true;
}

bool EntranceMaker::PlanDelete(const FEntranceMakerTables& Tables, FName Row, FAEWDeletePlan& Plan, TArray<FString>& Log)
{
	Plan = FAEWDeletePlan();
	FEntranceRequest R;
	if (!ReadEntrance(Tables, Row, R))
	{
		Log.Add(FString::Printf(TEXT("ERROR: entrance %s isn't in the table any more."), *Row.ToString()));
		return false;
	}
	if (R.bVictory)
	{
		return PlanVictoryDelete(Tables, R, Plan, Log);
	}
	Plan.What = FString::Printf(TEXT("entrance %s, %s"), *Row.ToString(), *R.DisplayName);
	Plan.Composites = { Tables.BaseEntrance, Tables.BaseUnlock };
	Plan.AddRow(Tables.Entrance, Row);

	const UScriptStruct* Struct = Tables.Entrance->GetRowStruct();
	const FString Folder = FolderFor(R);
	bool bGame = false;
	bool bUnlockShared = false;
	bool bFolderShared = false;
	for (const UDataTable* Table : Sources({ Tables.BaseEntrance, Tables.Entrance }))
	{
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			if (Pair.Key == Row)
			{
				bGame |= Table != Tables.Entrance;
				continue;
			}
			int64 Unlock = 0;
			bUnlockShared |= GetInt(Table->GetRowStruct(), Pair.Value, TEXT("UnlockItemId"), Unlock) && Unlock == R.UnlockID;
			for (const TCHAR* Field : { TEXT("LevelSequence"), TEXT("MontagePathSingle"), TEXT("MontagePathTag01"), TEXT("MontagePathTag02") })
			{
				bFolderShared |= AEWTables::GetPath(Table->GetRowStruct(), Pair.Value, Field).StartsWith(Folder + TEXT("/"));
			}
		}
	}
	if (bGame)
	{
		Plan.Notes.Add(TEXT("The game has an entrance with this ID and uses its own again. The assets stay."));
	}
	else
	{
		if (!bUnlockShared && R.UnlockID > 0)
		{
			Plan.AddRow(Tables.Unlock, AEWTables::UnlockRowName(R.UnlockID));
		}
		if (!bFolderShared && AEWTables::GetPath(Struct, Tables.Entrance->FindRowUnchecked(Row), TEXT("LevelSequence")).StartsWith(Folder + TEXT("/")))
		{
			Plan.Folder = Folder;
			AEWDelete::AssetsIn(Folder, Plan.Packages);
		}
		else
		{
			Plan.Notes.Add(TEXT("Its assets aren't in a folder of its own, so they stay."));
		}
	}
	if (Plan.Packages.Contains(Settings()->TemplateSequence.GetLongPackageName()))
	{
		Plan.Notes.Add(TEXT("WARNING: its sequence is the template for new entrances. You have to pick another one."));
	}
	if (AEWDelete::IsEssential(Plan))
	{
		Log.Add(FString::Printf(TEXT("ERROR: entrance %s is part of Essentials, so it isn't deleted."), *Row.ToString()));
		return false;
	}
	Plan.UsedBy = AEWDelete::UsersOf(Plan.Packages, { Tables.Entrance, Tables.BaseEntrance });
	return true;
}

bool EntranceMaker::FitSequence(ULevelSequence* Sequence, float Seconds, bool bStretch, float FadeOutSeconds, TArray<FString>& Log)
{
	UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
	if (!MovieScene || Seconds <= 0.f)
	{
		return false;
	}
	const FFrameRate Tick = MovieScene->GetTickResolution();
	const TRange<FFrameNumber> Old = MovieScene->GetPlaybackRange();
	const FFrameNumber Start = LowerOf(Old);
	const FFrameNumber OldEnd = UpperOf(Old);
	const FFrameNumber NewEnd = Start + Tick.AsFrameNumber(Seconds);
	const FFrameNumber FadeAt = NewEnd - Tick.AsFrameNumber(FadeOutSeconds);
	const FFrameNumber NearOldEnd = OldEnd - Tick.AsFrameNumber(FadeOutSeconds + 1.0);

	MovieScene->Modify();
	TArray<UMovieSceneSection*> AllSections;
	TArray<UMovieSceneSection*> EventSections;
	CollectSections(MovieScene, AllSections, EventSections);

	int32 Moved = 0;
	int32 Fades = 0;
	for (UMovieSceneSection* Section : AllSections)
	{
		Section->Modify();
		const bool bEvent = EventSections.Contains(Section);
		for (const FMovieSceneChannelEntry& Entry : Section->GetChannelProxy().GetAllEntries())
		{
			for (FMovieSceneChannel* Channel : Entry.GetChannels())
			{
				if (!Channel)
				{
					continue;
				}
				TArray<FFrameNumber> Times;
				TArray<FKeyHandle> Handles;
				Channel->GetKeys(TRange<FFrameNumber>::All(), &Times, &Handles);
				if (Times.Num() == 0)
				{
					continue;
				}
				int32 Last = 0;
				for (int32 i = 0; i < Times.Num(); ++i)
				{
					if (Times[i] > Times[Last]) Last = i;
				}
				const bool bFade = bEvent && Times[Last] >= NearOldEnd;
				for (int32 i = 0; i < Times.Num(); ++i)
				{
					Times[i] = (bFade && i == Last) ? FadeAt : Remap(Times[i], Start, OldEnd, NewEnd, bStretch);
				}
				Channel->SetKeyTimes(Handles, Times);
				Moved += Times.Num();
				Fades += bFade ? 1 : 0;
			}
		}
		const bool bHasStart = Section->HasStartFrame();
		const bool bHasEnd = Section->HasEndFrame();
		if (bHasStart || bHasEnd)
		{
			const FFrameNumber S0 = bHasStart ? Section->GetInclusiveStartFrame() : FFrameNumber(0);
			const FFrameNumber S1 = bHasEnd ? Section->GetExclusiveEndFrame() : FFrameNumber(0);
			TRange<FFrameNumber> NewRange = Section->GetRange();
			if (bHasStart)
			{
				NewRange.SetLowerBound(TRangeBound<FFrameNumber>::Inclusive(bStretch ? Remap(S0, Start, OldEnd, NewEnd, true) : S0));
			}
			if (bHasEnd)
			{
				NewRange.SetUpperBound(TRangeBound<FFrameNumber>::Exclusive(Remap(S1, Start, OldEnd, NewEnd, bStretch)));
			}
			Section->SetRange(NewRange);
		}
	}

	MovieScene->SetPlaybackRange(Start, (NewEnd - Start).Value);
	const double StartSec = Tick.AsSeconds(FFrameTime(Start));
	MovieScene->SetWorkingRange(StartSec - 1.0, StartSec + Seconds + 1.0);
	MovieScene->SetViewRange(StartSec - 1.0, StartSec + Seconds + 1.0);
	Sequence->MarkPackageDirty();

	Log.Add(FString::Printf(TEXT("%s: %.2f s -> %.2f s (%s), %d sections, %d keys, fade-out at %.2f s%s"),
		*Sequence->GetName(), Tick.AsSeconds(FFrameTime(OldEnd - Start)), Seconds, bStretch ? TEXT("stretched") : TEXT("extended"),
		AllSections.Num(), Moved, Tick.AsSeconds(FFrameTime(FadeAt - Start)), Fades ? TEXT("") : TEXT(" (no fade-out event found near the old end)")));
	return true;
}

bool EntranceMaker::MakeEntrance(const FEntranceMakerTables& Tables, const FEntranceRequest& R, TArray<FString>& Log)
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

	const UEntranceMakerSettings* S = Settings();
	USkeleton* Skeleton = Cast<USkeleton>(S->Skeleton.TryLoad());
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();

	const FString Base = AssetBase(R);
	const FString Folder = FolderFor(R);
	const FString FbxFolder = Folder / TEXT("FBX");
	const FString SequenceName = TEXT("LS_") + Base;

	TArray<UAnimSequence*> Anims;
	if (R.bEditing)
	{
		ULevelSequence* Unused = nullptr;
		LoadAssets(Tables, RowOf(R), Anims, Unused);
	}
	Anims.SetNumZeroed(R.Wrestlers());
	for (int32 i = 0; i < R.Wrestlers(); ++i)
	{
		FVector Baked = ReadOffset(Anims[i]);
		if (!R.FbxFiles[i].IsEmpty())
		{
			Anims[i] = ImportFbx(R.FbxFiles[i], FbxFolder, TEXT("A_") + AssetBase(R, i), Skeleton, Log);
			Baked = FVector::ZeroVector;
			if (Anims[i])
			{
				Log.Add(FString::Printf(TEXT("imported %s (%.2f s), Enable Root Motion off"), *Anims[i]->GetPathName(), Anims[i]->SequenceLength));
			}
		}
		if (!Anims[i])
		{
			Log.Add(FString::Printf(TEXT("ERROR: no animation for wrestler %d."), i + 1));
			return false;
		}
		if (!SetOffset(Anims[i], Baked, i > 0 ? R.Offsets[i] : FVector::ZeroVector, Log))
		{
			return false;
		}
	}
	const float Seconds = EntranceCameras::Length(Anims);
	for (int32 i = 0; i < Anims.Num(); ++i)
	{
		if (Seconds - Anims[i]->SequenceLength > 0.1f)
		{
			Log.Add(FString::Printf(TEXT("warning: member %d's animation is %.1f s shorter; it holds its last pose until the end."), i + 1, Seconds - Anims[i]->SequenceLength));
		}
	}

	const FScopedTransaction Transaction(LOCTEXT("MakeEntrance", "Make AEW Entrance"));

	TArray<UAnimMontage*> Montages;
	for (int32 i = 0; i < Anims.Num(); ++i)
	{
		UAnimMontage* Montage = MakeMontage(Anims[i], FbxFolder, TEXT("AM_") + AssetBase(R, i), Skeleton, Log);
		if (!Montage)
		{
			return false;
		}
		Montages.Add(Montage);
	}

	ULevelSequence* Sequence = LoadObject<ULevelSequence>(nullptr, *ObjectPath(Folder / SequenceName), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Sequence && !HasTemplate(R))
	{
		Sequence = EntranceCameras::Build(Folder, SequenceName, Anims, R.Location, R.Yaw, CamerasOf(R), Log);
		if (!Sequence)
		{
			return false;
		}
	}
	else if (!Sequence)
	{
		ULevelSequence* Template = Cast<ULevelSequence>(FSoftObjectPath(R.TemplateSequence).TryLoad());
		Sequence = Template ? Cast<ULevelSequence>(AssetTools.DuplicateAsset(SequenceName, Folder, Template)) : nullptr;
		if (!Sequence)
		{
			Log.Add(TEXT("ERROR: could not copy the template sequence to ") + Folder / SequenceName);
			return false;
		}
		Log.Add(FString::Printf(TEXT("copied %s -> %s"), *Template->GetName(), *Sequence->GetPathName()));
		FitSequence(Sequence, Seconds, S->bStretchTemplate, S->FadeOutSeconds, Log);
	}
	else if (R.Cameras.bKnown)
	{
		EntranceCameras::Update(Sequence, Anims, R.Location, R.Yaw, CamerasOf(R), true, Log);
	}
	else
	{
		FitSequence(Sequence, Seconds, S->bStretchTemplate, S->FadeOutSeconds, Log);
	}

	const FString LabelPackage = Folder / (TEXT("PAL_") + Base);
	TArray<UPackage*> Packages = { Sequence->GetOutermost() };
	TArray<UObject*> Assets = { Sequence };
	for (int32 i = 0; i < Anims.Num(); ++i)
	{
		Assets.Append({ Anims[i], Montages[i] });
		Packages.Append({ Anims[i]->GetOutermost(), Montages[i]->GetOutermost() });
	}
	const auto Finish = [&](int32 Chunk)
	{
		if (S->bSaveChangesAutomatically)
		{
			FEditorFileUtils::PromptForCheckoutAndSave(Packages, false, false);
			Log.Add(FString::Printf(TEXT("saved %d package(s)"), Packages.Num()));
		}
		Log.Add(FString::Printf(TEXT("done: %s goes in chunk %d; the tables go in the table chunks. Package Project builds the paks."), *Folder, Chunk));
		return true;
	};
	if (R.bVictory)
	{
		const FVictoryAssets Used = { Sequence->GetOutermost()->GetName(), Montages[0]->GetOutermost()->GetName(), Montages.Num() > 1 ? Montages[1]->GetOutermost()->GetName() : FString() };
		const int32 VictoryChunk = AEWPackaging::ResolveChunk(LabelPackage, R.ChunkID, &Log);
		AEWPackaging::UpdateLabel(LabelPackage, VictoryChunk, Assets, true, true, Packages, &Log);
		if (!WriteVictory(Tables, R, Used, LabelPackage, Packages, Log))
		{
			Log.Add(TEXT("The assets were made, but the table rows were not changed."));
			return false;
		}
		return Finish(VictoryChunk);
	}

	FString Err;
	TArray<FString> RowErrors;
	const UScriptStruct* EntranceStruct = Tables.Entrance->GetRowStruct();
	FRowBuffer EntranceRow(EntranceStruct);
	FName TemplateRow;
	const FName EntranceRowName(*FString::FromInt(R.EntranceID));
	if (const uint8* Existing = Tables.Entrance->FindRowUnchecked(EntranceRowName))
	{
		EntranceStruct->CopyScriptStruct(EntranceRow.Memory, Existing);
	}
	else if (const uint8* Template = FindEntranceTemplate(Tables, R.Kind, TemplateRow))
	{
		EntranceStruct->CopyScriptStruct(EntranceRow.Memory, Template);
		Log.Add(FString::Printf(TEXT("entrance row defaults from row %s"), *TemplateRow.ToString()));
	}
	const bool bGroup = R.Kind != EEntranceKind::Single;
	TArray<FFieldValue> EntranceValues = {
		{ TEXT("LevelSequence"), Sequence->GetPathName() },
		{ TEXT("MontagePathSingle"), bGroup ? FString(TEXT("None")) : Montages[0]->GetPathName() },
		{ TagFields[0], bGroup ? Montages[0]->GetPathName() : FString(TEXT("None")) },
		{ TagFields[1], bGroup ? Montages[1]->GetPathName() : FString(TEXT("None")) },
		{ TEXT("Location"), FString::Printf(TEXT("(X=%f,Y=%f,Z=%f)"), R.Location.X, R.Location.Y, R.Location.Z) },
		{ TEXT("Rotation"), FString::Printf(TEXT("(Pitch=0.000000,Yaw=%f,Roll=0.000000)"), R.Yaw) },
		{ TEXT("AnimationType"), bGroup ? TEXT("TagNormal") : TEXT("SingleNormal") },
		{ TEXT("UnlockItemId"), FString::FromInt(R.UnlockID) },
	};
	if (bGroup)
	{
		EntranceValues.Add({ TEXT("CastID01"), TEXT("0") });
		EntranceValues.Add({ TEXT("CastID02"), TEXT("1") });
	}
	for (const FFieldValue& Value : EntranceValues)
	{
		if (!SetByText(EntranceStruct, EntranceRow.Memory, Value.Key, Value.Value, Err))
		{
			(!bGroup && FCString::Strncmp(Value.Key, TEXT("MontagePathTag"), 14) == 0 ? Log : RowErrors).Add(Err);
		}
	}

	const UScriptStruct* UnlockStruct = Tables.Unlock->GetRowStruct();
	FRowBuffer UnlockRow(UnlockStruct);
	const FName UnlockRowName = AEWTables::UnlockRowName(R.UnlockID);
	if (const uint8* Existing = Tables.Unlock->FindRowUnchecked(UnlockRowName))
	{
		UnlockStruct->CopyScriptStruct(UnlockRow.Memory, Existing);
	}
	else if (const uint8* Template = FindUnlockTemplate(Tables, TemplateRow))
	{
		UnlockStruct->CopyScriptStruct(UnlockRow.Memory, Template);
		Log.Add(FString::Printf(TEXT("unlock row defaults from %s"), *TemplateRow.ToString()));
	}
	AEWTables::MakeUnlocked(UnlockStruct, UnlockRow.Memory);
	const FFieldValue UnlockValues[] = {
		{ TEXT("UniqueID"), FString::FromInt(R.UnlockID) },
		{ TEXT("UnlockCategory"), TEXT("EntranceMotion") },
		{ TEXT("DefaultUnlocked"), TEXT("True") },
		{ TEXT("DisplayText"), AEWTables::InvText(R.DisplayName) },
	};
	for (const FFieldValue& Value : UnlockValues)
	{
		if (!SetByText(UnlockStruct, UnlockRow.Memory, Value.Key, Value.Value, Err)) RowErrors.Add(Err);
	}
	if (RowErrors.Num() > 0)
	{
		for (const FString& E : RowErrors) Log.Add(TEXT("ERROR: ") + E);
		Log.Add(TEXT("The assets were made, but the table rows were not changed."));
		return false;
	}

	AEWTables::ReplaceRow(Tables.Entrance, EntranceRowName, EntranceRow);
	Log.Add(FString::Printf(TEXT("%s: row %s (Location %.0f, %.0f, %.0f, yaw %.0f, unlock %d)"), *Tables.Entrance->GetName(),
		*EntranceRowName.ToString(), R.Location.X, R.Location.Y, R.Location.Z, R.Yaw, R.UnlockID));
	AEWTables::ReplaceRow(Tables.Unlock, UnlockRowName, UnlockRow);
	Log.Add(FString::Printf(TEXT("%s: row %s \"%s\" (default unlocked)"), *Tables.Unlock->GetName(), *UnlockRowName.ToString(), *R.DisplayName));
	AEWTables::RefreshComposite(Tables.BaseEntrance);
	AEWTables::RefreshComposite(Tables.BaseUnlock);

	Packages.Append({ Tables.Entrance->GetOutermost(), Tables.Unlock->GetOutermost() });
	const int32 Chunk = AEWPackaging::ResolveChunk(LabelPackage, R.ChunkID, &Log);
	AEWPackaging::UpdateLabel(LabelPackage, Chunk, Assets, true, true, Packages, &Log);
	AEWOwnership::SetOwner(Tables.Entrance, EntranceRowName, LabelPackage, false);
	AEWOwnership::SetOwner(Tables.Unlock, UnlockRowName, LabelPackage, true);
	Log.Add(FString::Printf(TEXT("rows %s and %s owned by %s"), *EntranceRowName.ToString(), *UnlockRowName.ToString(), *AEWOwnership::ModName(LabelPackage)));
	AEWPackaging::LabelSharedTables({ Tables.Entrance, Tables.BaseEntrance, Tables.Unlock, Tables.BaseUnlock }, Packages, &Log);

	return Finish(Chunk);
}

#undef LOCTEXT_NAMESPACE
