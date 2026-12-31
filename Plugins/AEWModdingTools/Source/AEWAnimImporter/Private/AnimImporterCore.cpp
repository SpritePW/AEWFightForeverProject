#include "AnimImporterCore.h"
#include "AnimImporterSettings.h"
#include "AEWDelete.h"
#include "AEWPackaging.h"
#include "MoveMaker.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimTypes.h"
#include "Animation/Skeleton.h"
#include "AssetData.h"
#include "AssetImportTask.h"
#include "AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Factories/FbxAnimSequenceImportData.h"
#include "Factories/FbxFactory.h"
#include "Factories/FbxImportUI.h"
#include "FileHelpers.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "Modules/ModuleManager.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

DEFINE_LOG_CATEGORY(LogAEWAnimImporter);

#define LOCTEXT_NAMESPACE "AEWAnimImporter"

namespace
{
	const float FastestRate = 1.75f;
	const TCHAR* const TemplateKey = TEXT("AEWMoveTemplate");

	const UAnimImporterSettings* Settings()
	{
		return GetDefault<UAnimImporterSettings>();
	}

	template <typename T>
	T* FindOrMake(const FString& Folder, const FString& Name, bool bOverwrite, TArray<FString>& Log)
	{
		const FString PackageName = Folder / Name;
		const FString Path = PackageName + TEXT(".") + Name;
		if (UObject* Found = StaticLoadObject(UObject::StaticClass(), nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			T* Typed = Cast<T>(Found);
			if (!Typed)
			{
				Log.Add(FString::Printf(TEXT("ERROR: %s is already there and is a %s."), *PackageName, *Found->GetClass()->GetName()));
				return nullptr;
			}
			if (!bOverwrite)
			{
				Log.Add(FString::Printf(TEXT("ERROR: %s is already there. Tick 'Update existing' to replace it."), *PackageName));
				return nullptr;
			}
			Typed->Modify();
			return Typed;
		}
		UPackage* Package = CreatePackage(*PackageName);
		Package->FullyLoad();
		T* Made = NewObject<T>(Package, *Name, RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Made);
		return Made;
	}

	int32 CopyNotifies(UAnimSequenceBase* Target, const UAnimSequenceBase* Source)
	{
		const float Scale = Source->SequenceLength > 0.f ? Target->SequenceLength / Source->SequenceLength : 1.f;
		Target->Notifies.Reset();
		Target->AnimNotifyTracks.Reset();
		for (const FAnimNotifyTrack& Track : Source->AnimNotifyTracks)
		{
			Target->AnimNotifyTracks.Add(FAnimNotifyTrack(Track.TrackName, Track.TrackColor));
		}
		if (Target->AnimNotifyTracks.Num() == 0)
		{
			Target->AnimNotifyTracks.Add(FAnimNotifyTrack(TEXT("1"), FLinearColor::White));
		}
		for (const FAnimNotifyEvent& Old : Source->Notifies)
		{
			FAnimNotifyEvent& New = Target->Notifies.AddDefaulted_GetRef();
			const float Time = FMath::Clamp(Old.GetTime() * Scale, 0.f, Target->SequenceLength);
			New.NotifyName = Old.NotifyName;
			New.TriggerWeightThreshold = Old.TriggerWeightThreshold;
			New.MontageTickType = Old.MontageTickType;
			New.NotifyTriggerChance = Old.NotifyTriggerChance;
			New.NotifyFilterType = Old.NotifyFilterType;
			New.NotifyFilterLOD = Old.NotifyFilterLOD;
			New.bTriggerOnDedicatedServer = Old.bTriggerOnDedicatedServer;
			New.bTriggerOnFollower = Old.bTriggerOnFollower;
			New.TrackIndex = FMath::Clamp(Old.TrackIndex, 0, Target->AnimNotifyTracks.Num() - 1);
			New.Guid = FGuid::NewGuid();
			New.Link(Target, Time);
			New.TriggerTimeOffset = GetTriggerTimeOffsetForType(Target->CalculateOffsetForNotify(Time));
			if (Old.Notify)
			{
				New.Notify = DuplicateObject<UAnimNotify>(Old.Notify, Target);
			}
			if (Old.NotifyStateClass)
			{
				New.NotifyStateClass = DuplicateObject<UAnimNotifyState>(Old.NotifyStateClass, Target);
				New.SetDuration(FMath::Min(Old.GetDuration() * Scale, Target->SequenceLength - Time));
				New.EndLink.Link(Target, Time + New.GetDuration());
			}
		}
		return Target->Notifies.Num();
	}

	void FillMontage(UAnimMontage* Montage, UAnimSequence* Sequence, const FAnimImportRequest& Request)
	{
		Montage->SetSkeleton(Sequence->GetSkeleton());
		if (Montage->SlotAnimTracks.Num() == 0)
		{
			Montage->AddSlot(FAnimSlotGroup::DefaultSlotName);
		}
		FAnimSegment Segment;
		Segment.AnimReference = Sequence;
		Segment.StartPos = 0.f;
		Segment.AnimStartTime = 0.f;
		Segment.AnimEndTime = Sequence->SequenceLength;
		Segment.AnimPlayRate = Request.PlayRate;
		Segment.LoopingCount = 1;
		Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Reset();
		Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Add(Segment);
		Montage->SetSequenceLength(Sequence->SequenceLength / Request.PlayRate);

		if (Montage->CompositeSections.Num() == 0)
		{
			FCompositeSection Section;
			Section.SectionName = TEXT("Default");
			Montage->CompositeSections.Add(Section);
		}
		Montage->CompositeSections.SetNum(1);
		FCompositeSection& First = Montage->CompositeSections[0];
		First.Link(Montage, 0.f);
		First.NextSectionName = Request.bLoop ? First.SectionName : NAME_None;
		Montage->BlendIn.SetBlendTime(Request.BlendIn);
		Montage->BlendOut.SetBlendTime(Request.BlendOut);
		Montage->BlendOutTriggerTime = 0.f;
		Montage->ClampNotifiesAtEndOfSequence();
	}

	void AddEvent(UAnimMontage* Montage, const FAnimEventPick& Event, const TCHAR* What, float Rate, float FileFps, bool bAsked, TArray<FString>& Log)
	{
		if (Event.Frame < 0 && !Event.NotifyClass.IsEmpty() && bAsked)
		{
			Log.Add(FString::Printf(TEXT("warning: no %s sound added, set its frame."), What));
		}
		if (Event.Frame < 0 || Event.NotifyClass.IsEmpty())
		{
			return;
		}
		const float Time = float(Event.Frame) / FileFps / Rate;
		UClass* Class = FSoftClassPath(Event.NotifyClass).TryLoadClass<UAnimNotify>();
		if (!Class || Time < 0.f || Time > Montage->SequenceLength)
		{
			Log.Add(FString::Printf(TEXT("warning: no %s added, %s"), What, Class ? TEXT("its frame lies outside the animation.") : *(TEXT("not found: ") + Event.NotifyClass)));
			return;
		}
		if (Montage->AnimNotifyTracks.Num() == 0)
		{
			Montage->AnimNotifyTracks.Add(FAnimNotifyTrack(TEXT("1"), FLinearColor::White));
		}
		Montage->Notifies.RemoveAll([Class](const FAnimNotifyEvent& Old) { return Old.Notify && Old.Notify->GetClass() == Class; });
		FAnimNotifyEvent& New = Montage->Notifies.AddDefaulted_GetRef();
		FString Name = Class->GetName();
		Name.RemoveFromEnd(TEXT("_C"));
		New.NotifyName = FName(*Name);
		New.Guid = FGuid::NewGuid();
		New.Link(Montage, Time);
		New.TriggerTimeOffset = GetTriggerTimeOffsetForType(Montage->CalculateOffsetForNotify(Time));
		New.Notify = NewObject<UAnimNotify>(Montage, Class, NAME_None, RF_Transactional);
		Log.Add(FString::Printf(TEXT("  %s at %.2f s: %s"), What, Time, *Name));
	}

	void MoveEvent(UAnimSequenceBase* Montage, FAnimNotifyEvent& Event, float Start, float End)
	{
		Event.Link(Montage, Start);
		Event.TriggerTimeOffset = GetTriggerTimeOffsetForType(Montage->CalculateOffsetForNotify(Start));
		if (Event.NotifyStateClass)
		{
			Event.SetDuration(FMath::Max(End - Start, 0.f));
			Event.EndLink.Link(Montage, Start + Event.GetDuration());
		}
	}

	int32 AddSounds(UAnimSequence* Sequence, const TArray<FMoveSound>& Sounds, float FileFps, TArray<FString>& Log)
	{
		int32 Count = 0;
		for (const FMoveSound& Sound : Sounds)
		{
			Count += MoveMaker::AddSound(Sequence, Sound.Sound, float(Sound.Frame) / FileFps, Log) ? 1 : 0;
		}
		return Count;
	}

	bool IsHitSound(const FString& Sound)
	{
		return Sound.Contains(TEXT("/AsyncSFX_CustomNotify/"));
	}

	void Changed(UAnimSequence* Sequence)
	{
		Sequence->RefreshCacheData();
		Sequence->PostEditChange();
		Sequence->MarkPackageDirty();
	}

	bool IsFree(const FString& PackageName, bool bOverwrite, TArray<FString>& Log)
	{
		if (bOverwrite || !FPackageName::DoesPackageExist(PackageName))
		{
			return true;
		}
		Log.Add(FString::Printf(TEXT("ERROR: %s is already there. Tick 'Update existing' to replace it."), *PackageName));
		return false;
	}

	UAnimSequence* ImportSequence(const FString& File, const FString& Folder, const FString& Name, USkeleton* Skeleton, const FAnimImportRequest& Request, TArray<FString>& Log)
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
		Animation->CustomSampleRate = Request.Fps;
		Animation->bImportBoneTracks = true;
		Animation->bImportCustomAttribute = false;
		Animation->bRemoveRedundantKeys = false;
		Animation->bPreserveLocalTransform = false;

		TStrongObjectPtr<UAssetImportTask> Task(NewObject<UAssetImportTask>());
		Task->Filename = File;
		Task->DestinationPath = Folder;
		Task->DestinationName = Name;
		Task->bAutomated = true;
		Task->bReplaceExisting = Request.bOverwrite;
		Task->bSave = false;
		Task->Factory = Factory.Get();
		Task->Options = Options.Get();
		FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().ImportAssetTasks({ Task.Get() });

		UAnimSequence* Sequence = nullptr;
		int32 Count = 0;
		for (const FString& Path : Task->ImportedObjectPaths)
		{
			if (UAnimSequence* Candidate = Cast<UAnimSequence>(StaticFindObject(UObject::StaticClass(), nullptr, *Path)))
			{
				Sequence = Sequence ? Sequence : Candidate;
				++Count;
			}
		}
		SkeletonPackage->SetDirtyFlag(bWasDirty);
		if (!Sequence)
		{
			Log.Add(FString::Printf(TEXT("ERROR: no animation for this skeleton in %s; see the Output Log."), *FPaths::GetCleanFilename(File)));
			return nullptr;
		}
		if (Count > 1)
		{
			Log.Add(FString::Printf(TEXT("warning: %s holds %d animations, only %s is used. Export each one to a file of its own."), *FPaths::GetCleanFilename(File), Count, *Sequence->GetName()));
		}
		Sequence->bEnableRootMotion = Request.bRootMotion;
		Sequence->bForceRootLock = !Request.bRootMotion;
		Sequence->RootMotionRootLock = ERootMotionRootLock::RefPose;
		Sequence->PostEditChange();
		Sequence->MarkPackageDirty();
		return Sequence;
	}

	UAnimMontage* MakeAssets(const FString& File, const FString& BaseName, USkeleton* Skeleton, const FAnimImportRequest& Request, const FString& EventsOf, float Impact, bool bPair, bool bReplace, TArray<UObject*>& Assets, TArray<FString>& Log)
	{
		const FString Folder = AnimImporter::FolderFor(Request);
		if (!IsFree(Folder / (TEXT("A_") + BaseName), Request.bOverwrite, Log) || !IsFree(Folder / (TEXT("AM_") + BaseName), Request.bOverwrite, Log))
		{
			return nullptr;
		}
		UAnimSequence* Sequence = ImportSequence(File, Folder, TEXT("A_") + BaseName, Skeleton, Request, Log);
		if (!Sequence)
		{
			return nullptr;
		}
		Assets.Add(Sequence);
		UAnimMontage* Montage = FindOrMake<UAnimMontage>(Folder, TEXT("AM_") + BaseName, Request.bOverwrite, Log);
		if (!Montage)
		{
			return nullptr;
		}
		FillMontage(Montage, Sequence, Request);
		FString Copied;
		if (!Request.NotifySource.IsEmpty())
		{
			const UAnimSequenceBase* Source = Cast<UAnimSequenceBase>(FSoftObjectPath(Request.NotifySource).TryLoad());
			if (Source && Source != Montage)
			{
				Copied = FString::Printf(TEXT(", %d notifies from %s"), CopyNotifies(Montage, Source), *Source->GetName());
			}
			else
			{
				Log.Add(TEXT("warning: no notifies copied, could not use ") + Request.NotifySource);
			}
		}
		const float FileFps = Sequence->ImportFileFramerate > 1.f ? Sequence->ImportFileFramerate : float(Request.Fps);
		TArray<FString> Events;
		if (!EventsOf.IsEmpty() && Request.NotifySource.IsEmpty())
		{
			MoveMaker::GiveNotifies(Montage, EventsOf, Impact, Request.Hit.Frame < 0 ? -1.f : float(Request.Hit.Frame) / FileFps / Request.PlayRate, Events);
		}
		const FAnimNotifyEvent* Given = Montage->Notifies.FindByPredicate([](const FAnimNotifyEvent& Event) { return IsHitSound(MoveMaker::SoundIn(Event)); });
		const FString GivenHit = Given ? MoveMaker::SoundIn(*Given) : FString();
		const bool bKeepHit = !GivenHit.IsEmpty() && (GivenHit == Request.Hit.NotifyClass || (!bReplace && Request.bAddMove && Request.Hit.NotifyClass == FAnimImportRequest().Hit.NotifyClass));
		if (!bPair && !bKeepHit)
		{
			Montage->Notifies.RemoveAll([&GivenHit](const FAnimNotifyEvent& Event) { return !GivenHit.IsEmpty() && MoveMaker::SoundIn(Event) == GivenHit; });
			AddEvent(Montage, Request.Hit, TEXT("hit"), Request.PlayRate, FileFps, Request.bAddMove, Events);
		}
		if (bReplace)
		{
			Montage->Notifies.RemoveAll([](const FAnimNotifyEvent& Event)
			{
				const FString Sound = MoveMaker::SoundIn(Event);
				return !Sound.IsEmpty() && !IsHitSound(Sound);
			});
		}
		if (bReplace || Request.bAddMove || Request.Sounds.Num() > 0)
		{
			Sequence->Notifies.RemoveAll([](const FAnimNotifyEvent& Event) { return !MoveMaker::SoundIn(Event).IsEmpty(); });
		}
		if (Request.bCopySounds && !EventsOf.IsEmpty())
		{
			MoveMaker::GiveSounds(Sequence, EventsOf, Impact, Request.Hit.Frame < 0 ? -1.f : float(Request.Hit.Frame) / FileFps, Events);
		}
		const int32 Added = AddSounds(Sequence, Request.Sounds, FileFps, Events);
		if (Added > 0)
		{
			Events.Add(FString::Printf(TEXT("  %s: %d sounds of the list"), *Sequence->GetName(), Added));
		}
		Changed(Sequence);
		Montage->RefreshCacheData();
		Montage->PostEditChange();
		Montage->MarkPackageDirty();
		if (UMetaData* Notes = Montage->GetOutermost()->GetMetaData())
		{
			Notes->SetValue(Montage, TemplateKey, *FString::FromInt(Request.bAddMove ? Request.MoveTemplate : 0));
		}
		Assets.Add(Montage);
		Log.Add(FString::Printf(TEXT("%s: %.2f s, %d frames%s"), *Montage->GetPathName(), Montage->SequenceLength, Sequence->GetNumberOfFrames(), *Copied));
		Log.Append(Events);
		return Montage;
	}

	bool SavePackages(const TArray<UPackage*>& Packages, TArray<FString>& Log)
	{
		if (FEditorFileUtils::PromptForCheckoutAndSave(Packages, false, false) == FEditorFileUtils::PR_Success)
		{
			return true;
		}
		Log.Add(TEXT("ERROR: not every file could be saved, see the Output Log. Use File > Save All."));
		return false;
	}

	bool Finish(const FAnimImportRequest& Request, const TArray<UObject*>& Assets, const TArray<UPackage*>& Tables, TArray<FString>& Log)
	{
		if (Assets.Num() == 0)
		{
			return false;
		}
		TArray<UPackage*> Packages = Tables;
		for (UObject* Asset : Assets)
		{
			Packages.AddUnique(Asset->GetOutermost());
		}
		const FString Label = AnimImporter::LabelFor(Request);
		const int32 Chunk = AEWPackaging::ResolveChunk(Label, Request.ChunkID, &Log);
		AEWPackaging::UpdateLabel(Label, Chunk, Assets, true, true, Packages, &Log);
		if (Settings()->bSaveChangesAutomatically)
		{
			SavePackages(Packages, Log);
		}
		Log.Add(FString::Printf(TEXT("done: %d assets in %s, chunk %d"), Assets.Num(), *AnimImporter::FolderFor(Request), Chunk));
		return true;
	}

	float RateOf(const UAnimMontage* Montage)
	{
		return Montage && Montage->SlotAnimTracks.Num() > 0 && Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() > 0
			? FMath::Max(Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].AnimPlayRate, 0.01f) : 1.f;
	}

	UAnimSequence* SequenceOf(const UAnimMontage* Montage)
	{
		return Montage && Montage->SlotAnimTracks.Num() > 0 && Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() > 0
			? Cast<UAnimSequence>(Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].AnimReference) : nullptr;
	}

	float FpsOf(const UAnimMontage* Montage)
	{
		const UAnimSequence* Sequence = SequenceOf(Montage);
		return Sequence && Sequence->ImportFileFramerate > 1.f ? Sequence->ImportFileFramerate : 30.f;
	}

	float TimeOfEvent(const UAnimMontage* Montage, const TCHAR* ClassName, bool bMiddle)
	{
		float First = -1.f;
		for (const FAnimNotifyEvent& Event : Montage ? Montage->Notifies : TArray<FAnimNotifyEvent>())
		{
			const UObject* Object = Event.Notify ? static_cast<const UObject*>(Event.Notify) : Event.NotifyStateClass;
			if (Object && Object->GetClass()->GetName() == ClassName)
			{
				const float Time = Event.GetTime() + (bMiddle ? Event.GetDuration() * 0.5f : 0.f);
				First = First < 0.f ? Time : FMath::Min(First, Time);
			}
		}
		return First;
	}

	const FAnimNotifyEvent* HitSoundOf(const UAnimMontage* Montage)
	{
		return Montage ? Montage->Notifies.FindByPredicate([](const FAnimNotifyEvent& Event)
		{
			return Event.Notify && Event.Notify->GetClass()->GetPathName().Contains(TEXT("/AsyncSFX_CustomNotify/"));
		}) : nullptr;
	}

	float ImpactIn(const FMadeMove& Move, bool bReversal)
	{
		if (bReversal)
		{
			return TimeOfEvent(Move.Montages[EMoveRole::ReversalAttacker], TEXT("BP_AnimNotify_DA_C"), false);
		}
		const UAnimMontage* Attacker = Move.Montages[EMoveRole::Attacker];
		float Time = TimeOfEvent(Move.Montages[EMoveRole::Opponent], TEXT("BP_AnimNotify_DA_C"), false);
		if (Time < 0.f)
		{
			Time = TimeOfEvent(Attacker, TEXT("BP_AnimNotifyState_AOn_C"), true);
		}
		if (Time < 0.f)
		{
			const FAnimNotifyEvent* Sound = HitSoundOf(Attacker);
			Time = Sound ? Sound->GetTime() : -1.f;
		}
		return Time;
	}

	int32 FrameAt(const UAnimMontage* Montage, float Time)
	{
		return Montage && Time >= 0.f ? FMath::RoundToInt(Time * RateOf(Montage) * FpsOf(Montage)) : -1;
	}

	bool Retime(UAnimMontage* Montage, float NewRate, float OldImpact, float NewImpact, TArray<FString>& Log)
	{
		if (Montage->SlotAnimTracks.Num() == 0 || Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() != 1)
		{
			Log.Add(FString::Printf(TEXT("ERROR: %s has more than one animation in it, change its speed and events in the montage."), *Montage->GetName()));
			return false;
		}
		FAnimSegment& Segment = Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0];
		const float OldLength = Montage->SequenceLength;
		const float NewLength = (Segment.AnimEndTime - Segment.AnimStartTime) / NewRate;
		if (OldLength <= 0.f || NewLength <= 0.f)
		{
			return false;
		}
		const float Scale = NewLength / OldLength;
		TArray<FVector2D> Times;
		for (const FAnimNotifyEvent& Event : Montage->Notifies)
		{
			const float Start = Event.GetTime();
			const float End = Start + (Event.NotifyStateClass ? Event.GetDuration() : 0.f);
			const bool bAround = OldImpact >= 0.f && NewImpact >= 0.f && Start < OldImpact && End > OldImpact;
			Times.Add(bAround
				? FVector2D(FMath::Clamp(NewImpact + (Start - OldImpact) * Scale, 0.f, NewLength), FMath::Clamp(NewImpact + (End - OldImpact) * Scale, 0.f, NewLength))
				: FVector2D(MoveMaker::Moved(Start, OldImpact, NewImpact, OldLength, NewLength), MoveMaker::Moved(End, OldImpact, NewImpact, OldLength, NewLength)));
		}
		TArray<float> Sections;
		for (const FCompositeSection& Section : Montage->CompositeSections)
		{
			Sections.Add(Section.GetTime() * Scale);
		}
		Segment.AnimPlayRate = NewRate;
		Montage->SetSequenceLength(NewLength);
		for (int32 i = 0; i < Sections.Num(); ++i)
		{
			Montage->CompositeSections[i].Link(Montage, Sections[i]);
		}
		for (int32 i = 0; i < Times.Num(); ++i)
		{
			MoveEvent(Montage, Montage->Notifies[i], Times[i].X, Times[i].Y);
		}
		return true;
	}

	UAnimMontage* MontageFor(const FAssetData& Asset)
	{
		UObject* Object = Asset.GetAsset();
		if (UAnimMontage* Montage = Cast<UAnimMontage>(Object))
		{
			return Montage;
		}
		FString Name = Asset.AssetName.ToString();
		if (!Object || !Name.RemoveFromStart(TEXT("A_")))
		{
			return nullptr;
		}
		Name = TEXT("AM_") + Name;
		return Cast<UAnimMontage>(StaticLoadObject(UAnimMontage::StaticClass(), nullptr, *(Asset.PackagePath.ToString() / Name + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet));
	}

	struct FPartFile
	{
		FString File;
		int32 Role = EMoveRole::None;
	};

	bool GiveRoles(const TArray<FString>& Files, const FAnimImportRequest& Request, const FMoveTemplate& Template, TArray<FPartFile>& Out, TArray<FString>& Log)
	{
		const int32 Before = Log.Num();
		FString ByRole[EMoveRole::Count];
		TArray<FString> Loose;
		for (int32 Role = 0; Role < EMoveRole::Count; ++Role)
		{
			ByRole[Role] = Request.PartFiles[Role];
		}
		for (const FString& File : Files)
		{
			const int32 Role = AnimImporter::RoleOf(File);
			if (Role == EMoveRole::None)
			{
				Loose.Add(File);
			}
			else if (!ByRole[Role].IsEmpty())
			{
				Log.Add(FString::Printf(TEXT("ERROR: two files end in _%s."), MoveMaker::RoleName(Role)));
			}
			else
			{
				ByRole[Role] = File;
			}
		}
		Loose.Sort();
		const int32 Parts = Template.Parts();
		for (int32 Role = 0; Role < Parts && Loose.Num() > 0; ++Role)
		{
			if (ByRole[Role].IsEmpty())
			{
				ByRole[Role] = Loose[0];
				Loose.RemoveAt(0);
			}
		}
		if (Files.Num() > 0 && Parts == 1 && ByRole[EMoveRole::Attacker].IsEmpty() && ByRole[EMoveRole::Opponent].IsEmpty() != ByRole[EMoveRole::Partner].IsEmpty())
		{
			Swap(ByRole[EMoveRole::Attacker], ByRole[ByRole[EMoveRole::Opponent].IsEmpty() ? EMoveRole::Partner : EMoveRole::Opponent]);
		}
		for (const FString& File : Loose)
		{
			Log.Add(FString::Printf(TEXT("ERROR: %s is one file too many."), *FPaths::GetCleanFilename(File)));
		}
		const bool bReversal = !ByRole[EMoveRole::ReversalAttacker].IsEmpty() || !ByRole[EMoveRole::ReversalOpponent].IsEmpty() || !ByRole[EMoveRole::ReversalPartner].IsEmpty();
		if (bReversal && Template.ReversalParts() == 0)
		{
			Log.Add(FString::Printf(TEXT("ERROR: %s has no reversal to take the events from. Pick another move under 'Works like'."), *Template.Name));
			return false;
		}
		const bool bConnect = !ByRole[EMoveRole::ConnectAttacker].IsEmpty() || !ByRole[EMoveRole::ConnectOpponent].IsEmpty();
		if (bConnect && !Template.HasConnect())
		{
			Log.Add(FString::Printf(TEXT("ERROR: %s has no pair that plays when the strike connects. Pick another move under 'Works like'."), *Template.Name));
			return false;
		}
		for (int32 Role = 0; Role < EMoveRole::Count; ++Role)
		{
			const bool bNeeded = Role < EMoveRole::ReversalAttacker ? Role < Parts : Role >= EMoveRole::ConnectAttacker ? bConnect : bReversal && Role - EMoveRole::ReversalAttacker < Template.ReversalParts();
			if (bNeeded && ByRole[Role].IsEmpty() && Request.Existing[Role].IsValid())
			{
				continue;
			}
			if (bNeeded && ByRole[Role].IsEmpty())
			{
				Log.Add(FString::Printf(TEXT("ERROR: the animation of the %s is missing. A move like %s needs %d%s."), MoveMaker::RoleTitle(Role), *Template.Name, Parts,
					bReversal ? *FString::Printf(TEXT(" and %d for the reversal"), Template.ReversalParts()) : TEXT("")));
			}
			else if (!bNeeded && !ByRole[Role].IsEmpty())
			{
				Log.Add(FString::Printf(TEXT("ERROR: a move like %s has no animation for the %s."), *Template.Name, MoveMaker::RoleTitle(Role)));
			}
			else if (bNeeded)
			{
				FPartFile& Part = Out.AddDefaulted_GetRef();
				Part.File = ByRole[Role];
				Part.Role = Role;
			}
		}
		return Log.Num() == Before;
	}

	bool CheckRequest(const FAnimImportRequest& Request, TArray<FString>& Log)
	{
		const int32 Before = Log.Num();
		if (Request.SetName.IsEmpty() || AnimImporter::CleanName(Request.SetName) != Request.SetName)
		{
			Log.Add(TEXT("ERROR: the set name must be letters, digits and _ only."));
		}
		if (AnimImporter::CleanName(Request.AssetName) != Request.AssetName)
		{
			Log.Add(TEXT("ERROR: the asset name must be letters, digits and _ only."));
		}
		if (Request.Fps < 1 || Request.Fps > 60)
		{
			Log.Add(TEXT("ERROR: frames per second must be 1 to 60."));
		}
		if (Request.bAddMove && Request.MoveName.TrimStartAndEnd().IsEmpty())
		{
			Log.Add(TEXT("ERROR: give the move a name."));
		}
		if (Request.bAddMove && !MoveMaker::FindTemplate(Request.MoveTemplate).IsValid())
		{
			Log.Add(TEXT("ERROR: pick the move that yours should work like."));
		}
		if (Request.PlayRate < 0.1f || Request.PlayRate > 5.f)
		{
			Log.Add(TEXT("ERROR: the play speed must be 0.1 to 5."));
		}
		const bool bFine = Log.Num() == Before;
		if (bFine && Request.PlayRate > FastestRate)
		{
			Log.Add(FString::Printf(TEXT("warning: faster than %.2f looks hurried next to the game's own moves."), FastestRate));
		}
		return bFine;
	}
}

FAnimImportRequest::FAnimImportRequest()
{
	const FString SoundFolder = TEXT("/Game/GameData/Assets/AnimationEvent/AnimNotify/Sound/");
	Hit.NotifyClass = SoundFolder + TEXT("AsyncSFX_CustomNotify/BP_async_sfx_strike_punch_med.BP_async_sfx_strike_punch_med_C");
}

FString AnimImporter::CleanName(const FString& In)
{
	FString Out;
	for (const TCHAR C : In)
	{
		Out.AppendChar(FChar::IsAlnum(C) && C < 128 ? C : TEXT('_'));
	}
	return Out;
}

FString AnimImporter::FolderFor(const FAnimImportRequest& Request)
{
	FString Root = Settings()->OutputFolder.Path;
	if (!Root.StartsWith(TEXT("/")))
	{
		Root = TEXT("/Game/") + Root;
	}
	Root.RemoveFromEnd(TEXT("/"));
	return Root / Request.SetName;
}

FString AnimImporter::LabelFor(const FAnimImportRequest& Request)
{
	return Request.SetName.IsEmpty() ? FString() : FolderFor(Request) / (TEXT("PAL_") + Request.SetName);
}

int32 AnimImporter::RoleOf(const FString& File)
{
	const FString Name = FPaths::GetBaseFilename(File);
	for (int32 i = 0; i < 3; ++i)
	{
		const FString Letter = FString::Chr(TEXT('A') + i);
		for (const TCHAR* Word : { TEXT("_Rev"), TEXT("_Rev_"), TEXT("_Reversal"), TEXT("_Reversal_") })
		{
			if (Name.EndsWith(Word + Letter))
			{
				return EMoveRole::ReversalAttacker + i;
			}
		}
		if (i < 2 && (Name.EndsWith(TEXT("_Hit") + Letter) || Name.EndsWith(TEXT("_Hit_") + Letter)))
		{
			return EMoveRole::ConnectAttacker + i;
		}
	}
	for (int32 i = 0; i < 3; ++i)
	{
		if (Name.EndsWith(FString(TEXT("_")) + FString::Chr(TEXT('A') + i)))
		{
			return EMoveRole::Attacker + i;
		}
	}
	return EMoveRole::None;
}


bool AnimImporter::IsMade(const FAssetData& Asset)
{
	FAnimImportRequest Request;
	Request.SetName = FPackageName::GetShortName(Asset.PackagePath.ToString());
	return FolderFor(Request) == Asset.PackagePath.ToString() && FPackageName::DoesPackageExist(LabelFor(Request));
}

static TArray<FMoveSound> SoundsOf(const UAnimMontage* Montage, int32 Role)
{
	TArray<FMoveSound> Out;
	const auto Collect = [&](const UAnimSequenceBase* From, float Scale)
	{
		for (const FAnimNotifyEvent& Event : From->Notifies)
		{
			FMoveSound Sound;
			Sound.Role = Role;
			Sound.Frame = FMath::RoundToInt(Event.GetTime() * Scale);
			Sound.Sound = MoveMaker::SoundIn(Event);
			if (!Sound.Sound.IsEmpty() && (From != Montage || !IsHitSound(Sound.Sound)))
			{
				Out.Add(Sound);
			}
		}
	};
	if (const UAnimSequence* Sequence = SequenceOf(Montage))
	{
		Collect(Sequence, FpsOf(Montage));
		Collect(Montage, RateOf(Montage) * FpsOf(Montage));
	}
	Out.StableSort([](const FMoveSound& A, const FMoveSound& B) { return A.Frame < B.Frame; });
	return Out;
}

static bool SameSounds(const TArray<FMoveSound>& A, const TArray<FMoveSound>& B, int32 Role)
{
	const auto OfRole = [Role](const FMoveSound& Sound) { return Sound.Role == Role; };
	TArray<FMoveSound> Left = A.FilterByPredicate(OfRole);
	for (const FMoveSound& Sound : B.FilterByPredicate(OfRole))
	{
		if (Left.RemoveSingle(Sound) == 0)
		{
			return false;
		}
	}
	return Left.Num() == 0;
}

static bool RemoveSound(UAnimMontage* Montage, const FMoveSound& Sound)
{
	const auto Take = [&](UAnimSequenceBase* From, float Scale)
	{
		const int32 Index = From->Notifies.IndexOfByPredicate([&](const FAnimNotifyEvent& Event)
		{
			return FMath::RoundToInt(Event.GetTime() * Scale) == Sound.Frame && MoveMaker::SoundIn(Event) == Sound.Sound;
		});
		if (Index != INDEX_NONE)
		{
			From->Notifies.RemoveAt(Index);
		}
		return Index != INDEX_NONE;
	};
	return Take(SequenceOf(Montage), FpsOf(Montage)) || Take(Montage, RateOf(Montage) * FpsOf(Montage));
}

TArray<FMoveSound> AnimImporter::CopiedSounds(const FAnimEdit& Edit, const FAnimImportRequest& Request)
{
	TArray<FMoveSound> Out;
	const TSharedPtr<FMoveTemplate> Template = Request.MoveTemplate > 0 ? MoveMaker::FindTemplate(Request.MoveTemplate) : nullptr;
	for (int32 Role = 0; Template.IsValid() && Role < Edit.Montages.Num() && Role < EMoveRole::Count; ++Role)
	{
		const UAnimMontage* Montage = Edit.Montages[Role].Get();
		const UAnimSequence* Sequence = SequenceOf(Montage);
		if (!Sequence)
		{
			continue;
		}
		const bool bConnect = Role >= EMoveRole::ConnectAttacker;
		const bool bReversal = !bConnect && Role >= EMoveRole::ReversalAttacker;
		const int32 Frame = bConnect ? -1 : bReversal ? Request.ReversalHitFrame : Request.Hit.Frame;
		Out.Append(MoveMaker::SoundsFor(Template->Montages[Role], Role, bConnect ? -1.f : MoveMaker::ImpactTime(*Template, bReversal),
			Frame < 0 ? -1.f : float(Frame) / FpsOf(Montage), Sequence->SequenceLength, FpsOf(Montage)));
	}
	return Out;
}

bool AnimImporter::PlanDelete(const FAnimEdit& Edit, FAEWDeletePlan& Plan, TArray<FString>& Log)
{
	Plan = FAEWDeletePlan();
	const FString Folder = FolderFor(Edit.Before);
	const FString Label = LabelFor(Edit.Before);
	const TSet<FString> Others = MoveMaker::MontagesOfOthers(Edit.MoveId);
	TArray<FString> Sequences;
	TArray<FString> Kept;
	for (const TWeakObjectPtr<UAnimMontage>& Weak : Edit.Montages)
	{
		const UAnimMontage* Montage = Weak.Get();
		const FString Package = Montage ? Montage->GetOutermost()->GetName() : FString();
		if (!Package.StartsWith(Folder + TEXT("/")))
		{
			continue;
		}
		if (Others.Contains(Package))
		{
			Kept.AddUnique(Package);
			continue;
		}
		Plan.Packages.AddUnique(Package);
		for (const FSlotAnimationTrack& Slot : Montage->SlotAnimTracks)
		{
			for (const FAnimSegment& Segment : Slot.AnimTrack.AnimSegments)
			{
				const FString Sequence = Segment.AnimReference ? Segment.AnimReference->GetOutermost()->GetName() : FString();
				if (Sequence.StartsWith(Folder + TEXT("/")))
				{
					Sequences.AddUnique(Sequence);
				}
			}
		}
	}
	for (const FString& Sequence : Sequences)
	{
		const bool bUsed = AEWDelete::UsersOf({ Sequence }).ContainsByPredicate([&Plan, &Label](const FString& User) { return User != Label && !Plan.Packages.Contains(User); });
		(bUsed ? Kept : Plan.Packages).AddUnique(Sequence);
	}
	if (Edit.MoveId > 0)
	{
		Plan.What = FString::Printf(TEXT("move %d, %s"), Edit.MoveId, *Edit.Before.MoveName);
		MoveMaker::PlanRows(Edit.MoveId, Folder, Plan);
		Plan.Notes.Add(TEXT("Wrestlers who have this move need another one."));
	}
	else
	{
		Plan.What = Plan.Packages.Num() > 0 ? TEXT("the animation ") + FPackageName::GetShortName(Plan.Packages[0]) : TEXT("this animation");
	}
	if (Plan.Packages.Num() == 0 && Plan.Rows.Num() == 0)
	{
		Log.Add(TEXT("ERROR: nothing to delete, its assets are gone or another move uses them."));
		return false;
	}
	if (Kept.Num() > 0)
	{
		Plan.Notes.Add(TEXT("These stay, something else uses them:") + AEWDelete::ListOf(Kept));
	}

	TArray<FString> InSet;
	AEWDelete::AssetsIn(Folder, InSet);
	const int32 Rest = InSet.FilterByPredicate([&Plan, &Label](const FString& Package) { return Package != Label && !Plan.Packages.Contains(Package); }).Num();
	if (Rest == 0 && FPackageName::DoesPackageExist(Label))
	{
		Plan.Folder = Folder;
		Plan.Packages.AddUnique(Label);
	}
	else
	{
		Plan.KeptLabel = Label;
		Plan.Notes.Add(FString::Printf(TEXT("The other %d asset(s) of the set %s stay."), Rest, *Edit.Before.SetName));
	}
	if (AEWDelete::IsEssential(Plan) || AEWDelete::IsEssential(TArray<FString>{ Label }))
	{
		Log.Add(FString::Printf(TEXT("ERROR: the set %s is part of Essentials, so nothing is deleted."), *Edit.Before.SetName));
		return false;
	}
	TArray<UDataTable*> Tables = Plan.Composites;
	for (const TPair<UDataTable*, FName>& Row : Plan.Rows)
	{
		Tables.AddUnique(Row.Key);
	}
	Plan.UsedBy = AEWDelete::UsersOf(Plan.Packages, Tables);
	Plan.UsedBy.Remove(Label);
	return true;
}

bool AnimImporter::Read(const FAssetData& Asset, FAnimEdit& Edit, FAnimImportRequest& Request, TArray<FString>& Log)
{
	UAnimMontage* Picked = IsMade(Asset) ? MontageFor(Asset) : nullptr;
	if (!Picked || !SequenceOf(Picked))
	{
		Log.Add(FString::Printf(TEXT("%s wasn't made with the Move Maker."), *Asset.AssetName.ToString()));
		return false;
	}
	FMadeMove Move;
	const bool bMove = MoveMaker::FindMade(Picked, Move);
	if (!bMove)
	{
		Move.Montages[EMoveRole::Attacker] = Picked;
	}
	Edit = FAnimEdit();
	Edit.MoveId = Move.Id;
	const UAnimMontage* Main = nullptr;
	for (UAnimMontage* Montage : Move.Montages)
	{
		Edit.Montages.Add(Montage);
		Main = Main ? Main : Montage;
	}
	const UAnimSequence* Sequence = SequenceOf(Main);
	const FString DefaultSound = FAnimImportRequest().Hit.NotifyClass;

	Request = FAnimImportRequest();
	Request.SetName = FPackageName::GetShortName(Asset.PackagePath.ToString());
	Request.bOverwrite = true;
	Request.Fps = FMath::Clamp(FMath::RoundToInt(FpsOf(Main)), 1, 60);
	Request.bRootMotion = Sequence && Sequence->bEnableRootMotion;
	Request.PlayRate = RateOf(Main);
	Request.bLoop = Main->CompositeSections.Num() > 0 && Main->CompositeSections[0].NextSectionName == Main->CompositeSections[0].SectionName;
	Request.BlendIn = Main->BlendIn.GetBlendTime();
	Request.BlendOut = Main->BlendOut.GetBlendTime();
	const UAnimMontage* Attacker = Move.Montages[EMoveRole::Attacker];
	const FAnimNotifyEvent* Sound = HitSoundOf(Attacker);
	Request.Hit.NotifyClass = Sound ? Sound->Notify->GetClass()->GetPathName() : bMove ? FString() : DefaultSound;
	Request.Hit.Frame = FrameAt(Attacker, ImpactIn(Move, false));
	for (int32 Role = 0; Role < EMoveRole::Count; ++Role)
	{
		Request.Sounds.Append(SoundsOf(Move.Montages[Role], Role));
	}
	Request.bCopySounds = false;
	Request.ReversalHitFrame = FrameAt(Move.Montages[EMoveRole::ReversalAttacker], ImpactIn(Move, true));
	Request.bAddMove = bMove;
	Request.MoveId = Move.Id;
	Request.UnlockId = Move.UnlockId;
	Request.MoveName = Move.Name;
	if (UMetaData* Notes = Main->GetOutermost()->GetMetaData())
	{
		Request.MoveTemplate = bMove ? FCString::Atoi(*Notes->GetValue(Main, TemplateKey)) : 0;
	}
	Request.AssetName = Main->GetName();
	Request.AssetName.RemoveFromStart(TEXT("AM_") + Request.SetName + TEXT("_"));
	if (Edit.Montages.FilterByPredicate([](const TWeakObjectPtr<UAnimMontage>& Montage) { return Montage.IsValid(); }).Num() > 1)
	{
		Request.AssetName.RemoveFromEnd(TEXT("_A"));
	}
	for (int32 Role = 0; Role < EMoveRole::Count && bMove; ++Role)
	{
		Request.Existing[Role] = Move.Montages[Role];
	}
	Edit.Before = Request;
	Log.Add(bMove ? FString::Printf(TEXT("---- edit move %d \"%s\""), Move.Id, *Move.Name) : FString::Printf(TEXT("---- edit %s"), *Picked->GetName()));
	return true;
}

bool AnimImporter::Save(const FAnimEdit& Edit, const FAnimImportRequest& Request, bool bFilesPicked, TArray<FString>& Log)
{
	FMadeMove Move;
	bool bAny = false;
	for (int32 Role = 0; Role < EMoveRole::Count && Role < Edit.Montages.Num(); ++Role)
	{
		Move.Montages[Role] = Edit.Montages[Role].Get();
		bAny |= Move.Montages[Role] != nullptr;
	}
	if (!bAny)
	{
		Log.Add(TEXT("ERROR: its montages are gone."));
		return false;
	}
	if (Request.PlayRate < 0.1f || Request.PlayRate > 5.f)
	{
		Log.Add(TEXT("ERROR: the play speed must be 0.1 to 5."));
		return false;
	}
	if (Edit.MoveId > 0 && Request.MoveName.TrimStartAndEnd().IsEmpty())
	{
		Log.Add(TEXT("ERROR: give the move a name."));
		return false;
	}
	const bool bNewFiles = Edit.MoveId <= 0 && bFilesPicked;
	const auto KeepsFile = [&](int32 Role) { return !bNewFiles && Request.PartFiles[Role].IsEmpty(); };
	const int32 Problems = Log.Num();
	for (const FMoveSound& Sound : Request.Sounds)
	{
		if (Edit.Before.Sounds.Contains(Sound) || !KeepsFile(Sound.Role))
		{
			continue;
		}
		const UAnimSequence* Sequence = SequenceOf(Move.Montages[Sound.Role]);
		const FString Name = MoveMaker::SoundName(Sound.Sound);
		if (Sound.Sound.IsEmpty())
		{
			Log.Add(FString::Printf(TEXT("ERROR: pick a sound for frame %d, or remove the line."), Sound.Frame));
		}
		else if (!Sequence)
		{
			Log.Add(FString::Printf(TEXT("ERROR: %s: the %s has no animation in this move."), *Name, MoveMaker::RoleTitle(Sound.Role)));
		}
		else if (float(Sound.Frame) / FpsOf(Move.Montages[Sound.Role]) > Sequence->SequenceLength + 0.02f)
		{
			Log.Add(FString::Printf(TEXT("ERROR: %s: frame %d is past the end, the animation has %d."), *Name, Sound.Frame, FMath::RoundToInt(Sequence->SequenceLength * FpsOf(Move.Montages[Sound.Role]))));
		}
		else if (!FSoftObjectPath(Sound.Sound).TryLoad())
		{
			Log.Add(FString::Printf(TEXT("ERROR: %s isn't in this project."), *Name));
		}
	}
	if (Log.Num() > Problems)
	{
		Log.Add(TEXT("nothing saved"));
		return false;
	}
	const FAnimImportRequest& Before = Edit.Before;
	const float Rates[2] = { RateOf(Move.Montages[EMoveRole::Attacker]), RateOf(Move.Montages[EMoveRole::ReversalAttacker]) };
	const float Impacts[2] = { ImpactIn(Move, false), ImpactIn(Move, true) };
	TArray<UPackage*> Packages;
	bool bGood = true;
	const bool bPair = Move.Montages[EMoveRole::Attacker] && Move.Montages[EMoveRole::Opponent];
	for (int32 Role = 0; Role < EMoveRole::Count; ++Role)
	{
		UAnimMontage* Montage = Move.Montages[Role];
		if (!Montage)
		{
			continue;
		}
		Montage->Modify();
		const bool bConnect = Role >= EMoveRole::ConnectAttacker;
		const bool bReversal = !bConnect && Role >= EMoveRole::ReversalAttacker;
		const UAnimMontage* Clock = Move.Montages[bReversal ? EMoveRole::ReversalAttacker : EMoveRole::Attacker];
		const int32 NewFrame = bConnect ? -1 : bReversal ? Request.ReversalHitFrame : Request.Hit.Frame;
		const int32 OldFrame = bConnect ? -1 : bReversal ? Before.ReversalHitFrame : Before.Hit.Frame;
		const float OldImpact = bConnect ? -1.f : Impacts[bReversal ? 1 : 0];
		const bool bMoved = NewFrame >= 0 && NewFrame != OldFrame;
		const bool bRate = !FMath::IsNearlyEqual(Request.PlayRate, RateOf(Montage), 0.0001f);
		const float Fps = FpsOf(Montage);
		UAnimSequence* Sequence = SequenceOf(Montage);
		TArray<FMoveSound> Added;
		TArray<FMoveSound> Removed;
		if (Sequence && KeepsFile(Role) && !SameSounds(Request.Sounds, Before.Sounds, Role))
		{
			Added = Request.Sounds.FilterByPredicate([Role](const FMoveSound& Sound) { return Sound.Role == Role; });
			for (const FMoveSound& Sound : SoundsOf(Montage, Role))
			{
				if (Added.RemoveSingle(Sound) == 0)
				{
					Removed.Add(Sound);
				}
			}
			Sequence->Modify();
			for (const FMoveSound& Sound : Removed)
			{
				RemoveSound(Montage, Sound);
			}
		}
		if (bRate || (bMoved && OldImpact >= 0.f))
		{
			const float NewImpact = OldImpact < 0.f ? -1.f : bMoved ? float(NewFrame) / FpsOf(Clock) / Request.PlayRate : OldImpact * Rates[bReversal ? 1 : 0] / Request.PlayRate;
			bGood &= Retime(Montage, Request.PlayRate, OldImpact, NewImpact, Log);
		}
		if (Request.BlendIn != Before.BlendIn)
		{
			Montage->BlendIn.SetBlendTime(Request.BlendIn);
		}
		if (Request.BlendOut != Before.BlendOut)
		{
			Montage->BlendOut.SetBlendTime(Request.BlendOut);
		}
		if (Request.bLoop != Before.bLoop && Montage->CompositeSections.Num() > 0)
		{
			FCompositeSection& Last = Montage->CompositeSections.Last();
			Last.NextSectionName = Request.bLoop ? Montage->CompositeSections[0].SectionName : NAME_None;
		}
		if (Request.bRootMotion != Before.bRootMotion)
		{
			if (Sequence)
			{
				Sequence->Modify();
				Sequence->bEnableRootMotion = Request.bRootMotion;
				Sequence->bForceRootLock = !Request.bRootMotion;
				Sequence->PostEditChange();
				Sequence->MarkPackageDirty();
				Packages.AddUnique(Sequence->GetOutermost());
			}
		}
		const float NewHit = NewFrame < 0 ? -1.f : float(NewFrame) / FpsOf(Clock);
		const float OldHit = OldImpact < 0.f ? -1.f : OldImpact * Rates[bReversal ? 1 : 0];
		if (Sequence && (Added.Num() > 0 || Removed.Num() > 0))
		{
			const int32 Count = AddSounds(Sequence, Added, Fps, Log);
			bGood &= Count == Added.Num();
			Changed(Sequence);
			Packages.AddUnique(Sequence->GetOutermost());
			Log.Add(FString::Printf(TEXT("  %s: %d sounds added, %d removed"), *Sequence->GetName(), Count, Removed.Num()));
		}
		else if (Sequence && Sequence->Notifies.Num() > 0 && KeepsFile(Role) && SameSounds(Request.Sounds, Before.Sounds, Role) && bMoved && OldHit >= 0.f && NewHit >= 0.f)
		{
			Sequence->Modify();
			const float Length = Sequence->SequenceLength;
			for (FAnimNotifyEvent& Event : Sequence->Notifies)
			{
				const float Start = Event.GetTime();
				const float End = Start + (Event.NotifyStateClass ? Event.GetDuration() : 0.f);
				MoveEvent(Sequence, Event, MoveMaker::Moved(Start, OldHit, NewHit, Length, Length), MoveMaker::Moved(End, OldHit, NewHit, Length, Length));
			}
			Changed(Sequence);
			Packages.AddUnique(Sequence->GetOutermost());
			Log.Add(FString::Printf(TEXT("  %s: its sounds moved with the hit"), *Sequence->GetName()));
		}
		if (bMoved && OldImpact < 0.f && (Role == EMoveRole::Attacker || Role == EMoveRole::ReversalAttacker) && (bPair || bReversal || Request.Hit.NotifyClass.IsEmpty()))
		{
			Log.Add(FString::Printf(TEXT("warning: %s has no hit event, its hit frame can't be set."), *Montage->GetName()));
		}
		if (Role == EMoveRole::Attacker && !bPair)
		{
			const bool bNewSound = Request.Hit.NotifyClass != Before.Hit.NotifyClass;
			if (bNewSound && !Before.Hit.NotifyClass.IsEmpty())
			{
				Montage->Notifies.RemoveAll([&Before](const FAnimNotifyEvent& Event) { return Event.Notify && Event.Notify->GetClass()->GetPathName() == Before.Hit.NotifyClass; });
			}
			if (bNewSound || (bMoved && OldImpact < 0.f))
			{
				AddEvent(Montage, Request.Hit, TEXT("hit"), Request.PlayRate, Fps, true, Log);
			}
		}
		if (Edit.MoveId > 0 && Request.MoveTemplate != Before.MoveTemplate)
		{
			Montage->GetOutermost()->GetMetaData()->SetValue(Montage, TemplateKey, *FString::FromInt(Request.MoveTemplate));
		}
		Montage->RefreshCacheData();
		Montage->PostEditChange();
		Montage->MarkPackageDirty();
		Packages.AddUnique(Montage->GetOutermost());
		Log.Add(FString::Printf(TEXT("  %s: %.2f s"), *Montage->GetName(), Montage->SequenceLength));
	}
	if (Edit.MoveId > 0)
	{
		bGood &= MoveMaker::Rename(Edit.MoveId, Request.MoveName.TrimStartAndEnd().ToUpper(), Packages, Log);
	}
	if (Settings()->bSaveChangesAutomatically)
	{
		bGood &= SavePackages(Packages, Log);
	}
	else
	{
		Log.Add(TEXT("Not on disk yet: 'Save changes automatically' is off, use File > Save All."));
	}
	Log.Add(bGood ? TEXT("saved") : TEXT("ERROR: not everything could be changed."));
	return bGood;
}

bool AnimImporter::Import(const TArray<FString>& Files, const FAnimImportRequest& Request, TArray<UObject*>& OutAssets, TArray<FString>& Log)
{
	if (!CheckRequest(Request, Log))
	{
		return false;
	}
	USkeleton* Skeleton = Cast<USkeleton>(Settings()->Skeleton.TryLoad());
	if (!Skeleton)
	{
		Log.Add(TEXT("ERROR: skeleton not found: ") + Settings()->Skeleton.ToString());
		return false;
	}
	const TSharedPtr<FMoveTemplate> Template = Request.bAddMove ? MoveMaker::FindTemplate(Request.MoveTemplate) : nullptr;
	TArray<FPartFile> Parts;
	if (Template.IsValid())
	{
		if (!GiveRoles(Files, Request, *Template, Parts, Log))
		{
			return false;
		}
	}
	else
	{
		for (const FString& File : Files)
		{
			Parts.AddDefaulted_GetRef().File = File;
		}
	}
	UAnimMontage* Montages[EMoveRole::Count] = {};
	bool bAll = Parts.Num() > 0;
	TSet<FString> Names;
	FScopedSlowTask Slow(float(Parts.Num()), LOCTEXT("Importing", "Importing animations"));
	Slow.MakeDialog(true);
	for (const FPartFile& Part : Parts)
	{
		if (Slow.ShouldCancel())
		{
			Log.Add(TEXT("stopped"));
			bAll = false;
			break;
		}
		const FString Own = CleanName(FPaths::GetBaseFilename(Part.File));
		Slow.EnterProgressFrame(1.f, FText::FromString(Own));
		FString Name = Request.AssetName.IsEmpty() ? Own : Parts.Num() == 1 && (Part.Role == EMoveRole::Attacker || Part.Role == EMoveRole::None) ? Request.AssetName
			: Request.AssetName + TEXT("_") + (Template.IsValid() ? FString(MoveMaker::RoleName(Part.Role)) : Own);
		const UAnimMontage* Old = Part.Role < EMoveRole::Count ? Request.Existing[Part.Role].Get() : nullptr;
		if (Old)
		{
			Name = Old->GetName();
			Name.RemoveFromStart(TEXT("AM_") + Request.SetName + TEXT("_"));
		}
		else if (Names.Contains(Name))
		{
			Name += Template.IsValid() ? FString(TEXT("_")) + MoveMaker::RoleName(Part.Role) : FString::Printf(TEXT("_%d"), Names.Num() + 1);
		}
		Names.Add(Name);
		FString EventsOf;
		float Impact = -1.f;
		bool bPair = false;
		FAnimImportRequest ForFile = Request;
		if (Template.IsValid())
		{
			const bool bReversal = Part.Role >= EMoveRole::ReversalAttacker && Part.Role <= EMoveRole::ReversalPartner;
			const bool bConnect = Part.Role >= EMoveRole::ConnectAttacker;
			EventsOf = Template->Montages[Part.Role];
			bPair = Template->Parts() > 1 || bReversal || bConnect;
			Impact = bConnect ? -1.f : MoveMaker::ImpactTime(*Template, bReversal);
			if (bReversal || bConnect)
			{
				ForFile.Hit.Frame = bReversal ? Request.ReversalHitFrame : -1;
			}
			if (Part.Role != EMoveRole::Attacker && Part.Role != EMoveRole::ReversalOpponent)
			{
				ForFile.Hit.NotifyClass.Reset();
			}
			ForFile.Sounds.RemoveAll([&Part](const FMoveSound& Sound) { return Sound.Role != Part.Role; });
			const bool bNewPart = Request.Existing[EMoveRole::Attacker].IsValid() && ForFile.Sounds.Num() == 0;
			ForFile.bCopySounds = !Old && (Request.bCopySounds || bNewPart);
		}
		UAnimMontage* Montage = MakeAssets(Part.File, Request.SetName + TEXT("_") + Name, Skeleton, ForFile, EventsOf, Impact, bPair, Old != nullptr, OutAssets, Log);
		bAll &= Montage != nullptr;
		if (Part.Role < EMoveRole::Count)
		{
			Montages[Part.Role] = Montage;
		}
	}
	TArray<UPackage*> Tables;
	if (bAll && Template.IsValid())
	{
		FMoveRequest Move;
		Move.Template = Request.MoveTemplate;
		Move.Id = Request.MoveId;
		Move.UnlockId = Request.UnlockId;
		Move.Name = Request.MoveName.TrimStartAndEnd().ToUpper();
		Move.Label = LabelFor(Request);
		for (int32 Role = 0; Role < EMoveRole::Count; ++Role)
		{
			Move.Montages[Role] = Montages[Role] ? Montages[Role] : Request.Existing[Role].Get();
		}
		bAll = MoveMaker::AddRows(Move, Tables, Log);
	}
	return Finish(Request, OutAssets, Tables, Log) && bAll;
}

#undef LOCTEXT_NAMESPACE
