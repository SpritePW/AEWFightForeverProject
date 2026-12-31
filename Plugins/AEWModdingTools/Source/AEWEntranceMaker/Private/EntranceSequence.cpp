#include "EntranceCameras.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetRegistryModule.h"
#include "Camera/CameraActor.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneEvent.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "CineCameraActor.h"
#include "CineCameraComponent.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CustomEvent.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "LevelSequence.h"
#include "Misc/Crc.h"
#include "Misc/MessageDialog.h"
#include "MovieScene.h"
#include "MovieSceneEventUtils.h"
#include "MovieSceneObjectBindingID.h"
#include "MovieScenePossessable.h"
#include "MovieSceneSequenceEditor.h"
#include "MovieSceneSpawnable.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneCameraCutSection.h"
#include "Sections/MovieSceneEventTriggerSection.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "Tracks/MovieSceneEventTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/MetaData.h"
#include "UObject/Package.h"
#include "Editor.h"

namespace
{
	const TCHAR* const CameraPath = TEXT("/Game/GameData/Assets/Camera/BP_CutsceneCamera.BP_CutsceneCamera");
	const TCHAR* const UtilityPath = TEXT("/Game/GameData/Assets/Cutscene/BP_CutSceneUtillity.BP_CutSceneUtillity");
	const float SampleStep = 0.1f;
	const float KeyStep = 0.5f;

	const TCHAR* const ShotsKey = TEXT("AEWEntranceShots");
	const TCHAR* const MarkKey = TEXT("AEWEntranceMark");

	bool HipsPath(const UAnimSequence* Anim, TArray<FVector>& Out)
	{
		const USkeleton* Skeleton = Anim->GetSkeleton();
		if (!Skeleton || Anim->GetRawAnimationData().Num() == 0)
		{
			return false;
		}
		const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
		int32 Bone = Bones.FindBoneIndex(TEXT("J_Hips"));
		if (Bone == INDEX_NONE)
		{
			return false;
		}
		TMap<int32, int32> TrackOf;
		const TArray<FTrackToSkeletonMap>& Map = Anim->GetRawTrackToSkeletonMapTable();
		for (int32 Track = 0; Track < Map.Num(); ++Track)
		{
			TrackOf.Add(Map[Track].BoneTreeIndex, Track);
		}
		TArray<int32> Chain;
		for (; Bone != INDEX_NONE; Bone = Bones.GetParentIndex(Bone))
		{
			Chain.Add(Bone);
		}
		const FTransform Mesh(FRotator(0.f, -90.f, 0.f));
		const int32 Count = FMath::Max(2, FMath::CeilToInt(Anim->SequenceLength / SampleStep) + 1);
		TArray<FVector> Raw;
		Raw.Reserve(Count);
		for (int32 i = 0; i < Count; ++i)
		{
			FTransform Pose = FTransform::Identity;
			for (const int32 Index : Chain)
			{
				FTransform Local = Bones.GetRefBonePose()[Index];
				if (const int32* Track = TrackOf.Find(Index))
				{
					Anim->GetBoneTransform(Local, *Track, FMath::Min(i * SampleStep, Anim->SequenceLength), true);
				}
				Pose = Pose * Local;
			}
			const FVector Point = (Pose * Mesh).GetLocation();
			if (Point.ContainsNaN() || Point.Size() > 6000.f)
			{
				return false;
			}
			Raw.Add(Point);
		}
		const int32 Reach = 10;
		Out.Reset(Count);
		for (int32 i = 0; i < Count; ++i)
		{
			FVector Sum = FVector::ZeroVector;
			float Weight = 0.f;
			for (int32 k = FMath::Max(0, i - Reach); k <= FMath::Min(Count - 1, i + Reach); ++k)
			{
				const float W = FMath::Exp(-0.5f * FMath::Square((k - i) / 4.f));
				Sum += Raw[k] * W;
				Weight += W;
			}
			Out.Add(Sum / Weight);
		}
		return true;
	}

	float LowestCamera(const FVector& At)
	{
		const float FromRing = FMath::Max(FMath::Abs(At.X), FMath::Abs(At.Y));
		const float Ring = FMath::GetMappedRangeValueClamped(FVector2D(400.f, 520.f), FVector2D(25.f, -85.f), FromRing);
		const float Walkway = FMath::Abs(At.Y) < 792.f ? FMath::GetMappedRangeValueClamped(FVector2D(1030.f, 2371.f), FVector2D(-85.f, 95.f), At.X) : -85.f;
		return FMath::Max(Ring, Walkway);
	}

	FGuid AddSpawnable(ULevelSequence* Sequence, UObject* Source, const TCHAR* Name)
	{
		UMovieSceneSequence* Base = Sequence;
		const FGuid Guid = Base->CreateSpawnable(Source);
		if (Guid.IsValid())
		{
			if (FMovieSceneSpawnable* Spawnable = Sequence->GetMovieScene()->FindSpawnable(Guid))
			{
				Spawnable->SetName(Name);
			}
			Sequence->GetMovieScene()->SetObjectDisplayName(Guid, FText::FromString(Name));
		}
		return Guid;
	}

	void AddZoom(ULevelSequence* Sequence, const FGuid& CameraGuid, AActor& Camera, UCineCameraComponent& Lens, const FEntranceShot& Shot, float Start, float End)
	{
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		UMovieSceneSequence* Base = Sequence;
		const FGuid Guid = MovieScene->AddPossessable(Lens.GetName(), Lens.GetClass());
		if (FMovieScenePossessable* Possessable = MovieScene->FindPossessable(Guid))
		{
			Possessable->SetParent(CameraGuid);
		}
		if (FMovieSceneSpawnable* Spawnable = MovieScene->FindSpawnable(CameraGuid))
		{
			Spawnable->AddChildPossessable(Guid);
		}
		Base->BindPossessableObject(Guid, Lens, &Camera);

		UMovieSceneFloatTrack* Track = MovieScene->AddTrack<UMovieSceneFloatTrack>(Guid);
		Track->SetPropertyNameAndPath(TEXT("CurrentFocalLength"), TEXT("CurrentFocalLength"));
		UMovieSceneSection* Section = Track->CreateNewSection();
		Section->SetRange(TRange<FFrameNumber>::All());
		Track->AddSection(*Section);
		FMovieSceneFloatChannel* Channel = Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0);
		Channel->SetDefault(Shot.From.Lens);
		const FFrameRate Tick = MovieScene->GetTickResolution();
		const int32 Steps = FMath::Max(1, FMath::CeilToInt((End - Start) / (KeyStep * 0.5f)));
		for (int32 i = 0; i <= Steps; ++i)
		{
			const float Time = FMath::Lerp(Start, End, float(i) / Steps);
			Channel->AddCubicKey(Tick.AsFrameNumber(Time), EntranceCameras::ViewAt(Shot, Start, End, Time).Lens);
		}
		Channel->AutoSetTangents();
	}

	FGuid AddCamera(ULevelSequence* Sequence, UObject* Source, const FString& Name, const FEntranceShot& Shot, float Start, float End, const FEntrancePath& Path, const FVector& Location, float Yaw)
	{
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		const FGuid Guid = AddSpawnable(Sequence, Source, *Name);
		FMovieSceneSpawnable* Spawnable = Guid.IsValid() ? MovieScene->FindSpawnable(Guid) : nullptr;
		if (!Spawnable)
		{
			return FGuid();
		}
		if (ACineCameraActor* Camera = Cast<ACineCameraActor>(Spawnable->GetObjectTemplate()))
		{
			UCineCameraComponent* Lens = Camera->GetCineCameraComponent();
			Lens->CurrentFocalLength = Shot.From.Lens;
			Lens->FocusSettings.FocusMethod = ECameraFocusMethod::Disable;
			if (Shot.bMoves && !FMath::IsNearlyEqual(Shot.From.Lens, Shot.To.Lens, 0.01f))
			{
				AddZoom(Sequence, Guid, *Camera, *Lens, Shot, Start, End);
			}
		}

		UMovieScene3DTransformTrack* Track = MovieScene->AddTrack<UMovieScene3DTransformTrack>(Guid);
		Track->SetPropertyNameAndPath(TEXT("Transform"), TEXT("Transform"));
		UMovieScene3DTransformSection* Section = CastChecked<UMovieScene3DTransformSection>(Track->CreateNewSection());
		Section->SetRange(TRange<FFrameNumber>::All());
		Track->AddSection(*Section);
		const TArrayView<FMovieSceneFloatChannel*> Channels = Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		for (int32 i = 6; i < 9; ++i)
		{
			Channels[i]->SetDefault(1.f);
		}

		const FFrameRate Tick = MovieScene->GetTickResolution();
		const int32 Steps = FMath::Max(1, FMath::CeilToInt((End - Start) / (Shot.bMoves ? KeyStep * 0.5f : KeyStep)));
		float LastYaw = 0.f;
		for (int32 i = 0; i <= Steps; ++i)
		{
			const float Time = FMath::Lerp(Start, End, float(i) / Steps);
			FVector At;
			FRotator Look;
			EntranceCameras::Place(Shot, Start, End, Time, Path, Location, Yaw, At, Look);
			Look.Yaw = i == 0 ? Look.Yaw : LastYaw + FMath::FindDeltaAngleDegrees(LastYaw, Look.Yaw);
			LastYaw = Look.Yaw;
			const float Values[] = { At.X, At.Y, At.Z, 0.f, Look.Pitch, Look.Yaw };
			for (int32 c = 0; c < 6; ++c)
			{
				Channels[c]->AddCubicKey(Tick.AsFrameNumber(Time), Values[c]);
			}
		}
		for (int32 c = 0; c < 6; ++c)
		{
			Channels[c]->AutoSetTangents();
		}
		return Guid;
	}

	bool IsCamera(const FMovieSceneSpawnable& Spawnable)
	{
		return Spawnable.GetObjectTemplate() && Spawnable.GetObjectTemplate()->IsA<ACameraActor>();
	}

	bool AddCameras(ULevelSequence* Sequence, const UAnimSequence* Anim, const FVector& Location, float Yaw, const TArray<FEntranceShot>& Shots, TArray<FString>& Log)
	{
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		const float Seconds = Anim->SequenceLength;
		FEntrancePath Path;
		if (!Path.Load(Anim))
		{
			Log.Add(TEXT("warning: could not follow the wrestler in the animation, so the cameras stay at the start."));
		}
		UObject* Source = LoadObject<UBlueprint>(nullptr, CameraPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Source)
		{
			Log.Add(TEXT("warning: BP_CutsceneCamera isn't in the project; plain cameras are used."));
			Source = ACineCameraActor::StaticClass();
		}
		UMovieSceneCameraCutTrack* Cuts = CastChecked<UMovieSceneCameraCutTrack>(MovieScene->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass()));
		const FFrameRate Tick = MovieScene->GetTickResolution();
		for (int32 i = 0; i < Shots.Num(); ++i)
		{
			const float Start = EntranceCameras::StartOf(Shots, i);
			const float End = EntranceCameras::EndOf(Shots, i, Seconds);
			if (End - Start < 0.05f)
			{
				Log.Add(FString::Printf(TEXT("warning: shot %d starts after the end of the animation, so it is left out."), i + 1));
				continue;
			}
			const bool bLast = End >= Seconds - 0.05f;
			const FGuid Guid = AddCamera(Sequence, Source, FString::Printf(TEXT("Shot %d"), i + 1), Shots[i], Start, End, Path, Location, Yaw);
			if (!Guid.IsValid())
			{
				Log.Add(TEXT("ERROR: could not add a camera to the sequence."));
				return false;
			}
			UMovieSceneCameraCutSection* Section = CastChecked<UMovieSceneCameraCutSection>(Cuts->CreateNewSection());
			Section->SetRange(TRange<FFrameNumber>(Tick.AsFrameNumber(Start), Tick.AsFrameNumber(bLast ? Seconds + 1.f : End)));
			Section->SetCameraBindingID(UE::MovieScene::FRelativeObjectBindingID(Guid));
			Cuts->AddSection(*Section);
		}
		return true;
	}

	void SetLength(UMovieScene* MovieScene, float Seconds)
	{
		MovieScene->SetPlaybackRange(FFrameNumber(0), MovieScene->GetTickResolution().AsFrameNumber(Seconds).Value);
		MovieScene->SetWorkingRange(-1.0, Seconds + 1.0);
		MovieScene->SetViewRange(-1.0, Seconds + 1.0);
	}

	void AddView(FString& Out, const FEntranceView& View)
	{
		Out += FString::Printf(TEXT(" %.3f %.3f %.3f %.3f %.3f %.3f %.3f"), View.Position.X, View.Position.Y, View.Position.Z, View.LookAt.X, View.LookAt.Y, View.LookAt.Z, View.Lens);
	}

	FString StateText(const FEntranceCameras& Cameras, const FVector& Location, float Yaw, float Seconds)
	{
		const bool bMoves = Cameras.Shots.ContainsByPredicate([](const FEntranceShot& Shot) { return Shot.bMoves; });
		FString Out = FString::Printf(TEXT("%d %.3f %.3f %.3f %.3f %.3f %.3f %.3f"), bMoves ? 2 : 1, Cameras.FadeIn, Cameras.FadeOut, Location.X, Location.Y, Location.Z, Yaw, Seconds);
		for (const FEntranceShot& Shot : Cameras.Shots)
		{
			Out += FString::Printf(TEXT(" %.3f"), Shot.Seconds);
			AddView(Out, Shot.From);
			Out += Shot.bFollow ? TEXT(" 1") : TEXT(" 0");
			if (bMoves)
			{
				AddView(Out, Shot.bMoves ? Shot.To : Shot.From);
				Out += FString::Printf(TEXT(" %d %d"), Shot.bMoves ? 1 : 0, Shot.bSoft ? 1 : 0);
			}
		}
		return Out;
	}

	FString Fingerprint(UMovieScene* MovieScene)
	{
		uint32 Crc = 0;
		uint32 Cameras = 0;
		const auto Add = [&Crc](const void* Data, int32 Size) { Crc = FCrc::MemCrc32(Data, Size, Crc); };
		if (const UMovieSceneTrack* Cuts = MovieScene->GetCameraCutTrack())
		{
			for (const UMovieSceneSection* Section : Cuts->GetAllSections())
			{
				const int32 Range[] = { Section->HasStartFrame() ? Section->GetInclusiveStartFrame().Value : 0, Section->HasEndFrame() ? Section->GetExclusiveEndFrame().Value : 0 };
				Add(Range, sizeof(Range));
			}
		}
		for (int32 i = 0; i < MovieScene->GetSpawnableCount(); ++i)
		{
			FMovieSceneSpawnable& Spawnable = MovieScene->GetSpawnable(i);
			if (!IsCamera(Spawnable))
			{
				continue;
			}
			Cameras += Crc;
			Crc = 0;
			if (const ACineCameraActor* Camera = Cast<ACineCameraActor>(Spawnable.GetObjectTemplate()))
			{
				Add(&Camera->GetCineCameraComponent()->CurrentFocalLength, sizeof(float));
			}
			TArray<UMovieSceneSection*> Sections;
			if (const UMovieScene3DTransformTrack* Track = MovieScene->FindTrack<UMovieScene3DTransformTrack>(Spawnable.GetGuid()))
			{
				Sections.Append(Track->GetAllSections());
			}
			for (int32 k = 0; k < MovieScene->GetPossessableCount(); ++k)
			{
				const UMovieSceneFloatTrack* Zoom = MovieScene->GetPossessable(k).GetParent() == Spawnable.GetGuid()
					? MovieScene->FindTrack<UMovieSceneFloatTrack>(MovieScene->GetPossessable(k).GetGuid()) : nullptr;
				if (Zoom)
				{
					Sections.Append(Zoom->GetAllSections());
				}
			}
			for (UMovieSceneSection* Section : Sections)
			{
				for (FMovieSceneFloatChannel* Channel : Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>())
				{
					for (const FFrameNumber& Time : Channel->GetData().GetTimes())
					{
						Add(&Time.Value, sizeof(int32));
					}
					for (const FMovieSceneFloatValue& Value : Channel->GetData().GetValues())
					{
						Add(&Value.Value, sizeof(float));
					}
				}
			}
		}
		return FString::Printf(TEXT("%08x"), Cameras + Crc);
	}

	void Remember(ULevelSequence* Sequence, const FString& State)
	{
		UMetaData* Meta = Sequence->GetOutermost()->GetMetaData();
		Meta->SetValue(Sequence, ShotsKey, *State);
		Meta->SetValue(Sequence, MarkKey, *Fingerprint(Sequence->GetMovieScene()));
		Sequence->MarkPackageDirty();
	}

	bool AddFade(UMovieSceneEventTriggerSection* Section, UBlueprint* Director, UClass* Utility, FName Function, FFrameNumber Time, float FadeSeconds)
	{
		UMovieSceneEventTrack* Track = Section->GetTypedOuter<UMovieSceneEventTrack>();
		const FMovieSceneEventEndpointParameters Params = FMovieSceneEventEndpointParameters::Generate(Track);
		UK2Node_CustomEvent* Event = FMovieSceneEventUtils::CreateUserFacingEvent(Director, Params);
		UEdGraphPin* Bound = Event ? FMovieSceneEventUtils::FindBoundObjectPin(Event, Params.BoundObjectPinClass) : nullptr;
		if (!Bound)
		{
			return false;
		}

		UEdGraph* Graph = Event->GetGraph();
		UK2Node_CallFunction* Call = NewObject<UK2Node_CallFunction>(Graph);
		Call->FunctionReference.SetExternalMember(Function, Utility);
		Call->CreateNewGuid();
		Call->NodePosX = Event->NodePosX + 400;
		Call->NodePosY = Event->NodePosY;
		Graph->AddNode(Call, false, false);
		Call->PostPlacedNewNode();
		Call->AllocateDefaultPins();

		UEdGraphPin* Then = Event->FindPin(UEdGraphSchema_K2::PN_Then, EGPD_Output);
		UEdGraphPin* Execute = Call->FindPin(UEdGraphSchema_K2::PN_Execute, EGPD_Input);
		UEdGraphPin* Self = Call->FindPin(UEdGraphSchema_K2::PN_Self, EGPD_Input);
		UEdGraphPin* Length = Call->FindPin(TEXT("FadeFrame"), EGPD_Input);
		if (!Then || !Execute || !Self || !Length)
		{
			return false;
		}
		Then->MakeLinkTo(Execute);
		Bound->MakeLinkTo(Self);
		Length->DefaultValue = FString::SanitizeFloat(FadeSeconds);

		FMovieSceneEvent Key;
		FMovieSceneEventUtils::SetEndpoint(&Key, Section, Event, Bound);
		Section->EventChannel.GetData().AddKey(Time, Key);
		return true;
	}

	bool AddFades(ULevelSequence* Sequence, float Seconds, const FEntranceCameras& Cameras, TArray<FString>& Log)
	{
		UBlueprint* Utility = LoadObject<UBlueprint>(nullptr, UtilityPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		UClass* Class = Utility ? Utility->GeneratedClass.Get() : nullptr;
		if (!Class || !Class->FindFunctionByName(TEXT("Evt_Fadein")) || !Class->FindFunctionByName(TEXT("Evt_Fadeout")))
		{
			Log.Add(TEXT("warning: BP_CutSceneUtillity with Evt_Fadein and Evt_Fadeout isn't in the project, so the entrance has no fades."));
			return false;
		}
		FMovieSceneSequenceEditor* Editor = FMovieSceneSequenceEditor::Find(Sequence);
		UBlueprint* Director = Editor ? Editor->GetOrCreateDirectorBlueprint(Sequence) : nullptr;
		const FGuid Guid = Director ? AddSpawnable(Sequence, Utility, TEXT("Fades")) : FGuid();
		if (!Guid.IsValid())
		{
			Log.Add(TEXT("warning: could not add the fades to the sequence."));
			return false;
		}
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		UMovieSceneEventTrack* Track = MovieScene->AddTrack<UMovieSceneEventTrack>(Guid);
		UMovieSceneEventTriggerSection* Section = CastChecked<UMovieSceneEventTriggerSection>(Track->CreateNewSection());
		Section->SetRange(TRange<FFrameNumber>::All());
		Track->AddSection(*Section);
		FMovieSceneEventUtils::BindEventSectionToBlueprint(Section, Director);

		const FFrameRate Tick = MovieScene->GetTickResolution();
		const bool bIn = AddFade(Section, Director, Class, TEXT("Evt_Fadein"), FFrameNumber(0), Cameras.FadeIn);
		const bool bOut = AddFade(Section, Director, Class, TEXT("Evt_Fadeout"), Tick.AsFrameNumber(FMath::Max(0.f, Seconds - Cameras.FadeOut)), Cameras.FadeOut);
		FKismetEditorUtilities::CompileBlueprint(Director);
		if (!bIn || !bOut || Director->Status == BS_Error)
		{
			Log.Add(TEXT("warning: the fade events did not compile. Open the sequence and check its Director Blueprint."));
			return false;
		}
		return true;
	}

	bool UpdateFades(ULevelSequence* Sequence, float Seconds, const FEntranceCameras& Cameras, TArray<FString>& Log)
	{
		UBlueprint* Director = Sequence->GetDirectorBlueprint();
		if (!Director)
		{
			return AddFades(Sequence, Seconds, Cameras, Log);
		}
		TArray<UEdGraph*> Graphs;
		Director->GetAllGraphs(Graphs);
		TMap<const UEdGraphNode*, bool> FadeEvents;
		for (const UEdGraph* Graph : Graphs)
		{
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
				const FName Function = Call ? Call->FunctionReference.GetMemberName() : NAME_None;
				const bool bOut = Function == TEXT("Evt_Fadeout");
				if (!bOut && Function != TEXT("Evt_Fadein"))
				{
					continue;
				}
				UEdGraphPin* Length = Call->FindPin(TEXT("FadeFrame"), EGPD_Input);
				const UEdGraphPin* Execute = Call->FindPin(UEdGraphSchema_K2::PN_Execute, EGPD_Input);
				if (Length && Length->LinkedTo.Num() == 0)
				{
					Call->Modify();
					Length->DefaultValue = FString::SanitizeFloat(bOut ? Cameras.FadeOut : Cameras.FadeIn);
				}
				if (Execute && Execute->LinkedTo.Num() > 0)
				{
					FadeEvents.Add(Execute->LinkedTo[0]->GetOwningNode(), bOut);
				}
			}
		}
		if (FadeEvents.Num() == 0)
		{
			return AddFades(Sequence, Seconds, Cameras, Log);
		}

		UMovieScene* MovieScene = Sequence->GetMovieScene();
		const FFrameNumber FadeAt = MovieScene->GetTickResolution().AsFrameNumber(FMath::Max(0.f, Seconds - Cameras.FadeOut));
		bool bMoved = false;
		for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
		{
			for (UMovieSceneTrack* Track : Binding.GetTracks())
			{
				if (!Track || !Track->IsA<UMovieSceneEventTrack>())
				{
					continue;
				}
				for (UMovieSceneSection* Section : Track->GetAllSections())
				{
					UMovieSceneEventTriggerSection* Events = Cast<UMovieSceneEventTriggerSection>(Section);
					if (!Events)
					{
						continue;
					}
					TArray<FFrameNumber> Times;
					TArray<FKeyHandle> Handles;
					Events->EventChannel.GetKeys(TRange<FFrameNumber>::All(), &Times, &Handles);
					Events->Modify();
					for (const FKeyHandle Handle : Handles)
					{
						TMovieSceneChannelData<FMovieSceneEvent> Data = Events->EventChannel.GetData();
						const int32 Index = Data.GetIndex(Handle);
						FMovieSceneEvent* Event = Index == INDEX_NONE ? nullptr : &Data.GetValues()[Index];
						const UK2Node* Node = Event ? FMovieSceneEventUtils::FindEndpoint(Event, Events, Director) : nullptr;
						const bool* bOut = Node ? FadeEvents.Find(Node) : nullptr;
						if (bOut && *bOut)
						{
							Data.MoveKey(Index, FadeAt);
							bMoved = true;
						}
					}
				}
			}
		}
		FKismetEditorUtilities::CompileBlueprint(Director);
		if (!bMoved || Director->Status == BS_Error)
		{
			Log.Add(TEXT("warning: could not move the fade-out event. Open the sequence and check it."));
			return false;
		}
		return true;
	}
}

bool FEntrancePath::Load(const UAnimSequence* Anim)
{
	Points.Reset();
	if (!Anim || !HipsPath(Anim, Points))
	{
		Points.Reset();
		return false;
	}
	return true;
}

FVector FEntrancePath::At(float Time, const FVector& Location, float Yaw) const
{
	FVector Point(0.f, 0.f, 95.f);
	if (Points.Num() > 0)
	{
		const float Place = FMath::Clamp(Time / SampleStep, 0.f, float(Points.Num() - 1));
		const int32 Index = FMath::FloorToInt(Place);
		Point = FMath::Lerp(Points[Index], Points[FMath::Min(Index + 1, Points.Num() - 1)], Place - Index);
	}
	return Location + FRotator(0.f, Yaw, 0.f).RotateVector(Point);
}

TArray<FEntranceShot> EntranceCameras::DefaultShots(float Seconds)
{
	FEntranceShot Wide;
	Wide.Seconds = 6.f;
	Wide.From.Position = FVector(700.f, 300.f, 170.f);
	Wide.From.LookAt = FVector::ZeroVector;
	Wide.From.Lens = 26.f;
	FEntranceShot Front;
	Front.Seconds = 9.f;
	FEntranceShot Low;
	Low.Seconds = 8.f;
	Low.From.Position = FVector(320.f, -230.f, -45.f);
	Low.From.LookAt = FVector(0.f, 0.f, 20.f);
	Low.From.Lens = 24.f;
	const FEntranceShot Kinds[] = { Wide, Front, Low };

	TArray<FEntranceShot> Out;
	float Start = 0.f;
	do
	{
		FEntranceShot Shot = Kinds[Out.Num() % 3];
		if (Seconds - Start - Shot.Seconds < 3.f)
		{
			Shot.Seconds = FMath::Max(0.1f, Seconds - Start);
		}
		Start += Shot.Seconds;
		Out.Add(Shot);
	}
	while (Start < Seconds - 0.05f);
	return Out;
}

int32 EntranceCameras::ShotAt(const TArray<FEntranceShot>& Shots, float Time)
{
	float End = 0.f;
	for (int32 i = 0; i < Shots.Num(); ++i)
	{
		End += Shots[i].Seconds;
		if (Time < End - 0.001f)
		{
			return i;
		}
	}
	return Shots.Num() - 1;
}

float EntranceCameras::StartOf(const TArray<FEntranceShot>& Shots, int32 Index)
{
	float Start = 0.f;
	for (int32 i = 0; i < Index && i < Shots.Num(); ++i)
	{
		Start += Shots[i].Seconds;
	}
	return Start;
}

float EntranceCameras::EndOf(const TArray<FEntranceShot>& Shots, int32 Index, float Seconds)
{
	return Index >= Shots.Num() - 1 ? Seconds : FMath::Min(Seconds, StartOf(Shots, Index + 1));
}

FEntranceView EntranceCameras::ViewAt(const FEntranceShot& Shot, float Start, float End, float Time)
{
	if (!Shot.bMoves)
	{
		return Shot.From;
	}
	float Alpha = FMath::Clamp((Time - Start) / FMath::Max(0.01f, End - Start), 0.f, 1.f);
	Alpha = Shot.bSoft ? FMath::SmoothStep(0.f, 1.f, Alpha) : Alpha;
	FEntranceView View;
	View.Position = FMath::Lerp(Shot.From.Position, Shot.To.Position, Alpha);
	View.LookAt = FMath::Lerp(Shot.From.LookAt, Shot.To.LookAt, Alpha);
	View.Lens = FMath::Lerp(Shot.From.Lens, Shot.To.Lens, Alpha);
	const float FromRadius = Shot.From.Position.Size2D();
	const float ToRadius = Shot.To.Position.Size2D();
	if (Shot.bFollow && FromRadius > 20.f && ToRadius > 20.f)
	{
		const float FromAngle = FMath::RadiansToDegrees(FMath::Atan2(Shot.From.Position.Y, Shot.From.Position.X));
		const float ToAngle = FMath::RadiansToDegrees(FMath::Atan2(Shot.To.Position.Y, Shot.To.Position.X));
		const float Angle = FMath::DegreesToRadians(FromAngle + FMath::FindDeltaAngleDegrees(FromAngle, ToAngle) * Alpha);
		const float Radius = FMath::Lerp(FromRadius, ToRadius, Alpha);
		View.Position.X = FMath::Cos(Angle) * Radius;
		View.Position.Y = FMath::Sin(Angle) * Radius;
	}
	return View;
}

void EntranceCameras::Place(const FEntranceShot& Shot, float Start, float End, float Time, const FEntrancePath& Path, const FVector& Location, float Yaw, FVector& OutAt, FRotator& OutLook)
{
	const FRotator Facing(0.f, Yaw, 0.f);
	const FVector Hips = Path.At(Time, Location, Yaw);
	const FEntranceView View = ViewAt(Shot, Start, End, Time);
	OutAt = (Shot.bFollow ? Hips : Path.At(Start, Location, Yaw)) + Facing.RotateVector(View.Position);
	OutAt.Z = FMath::Max(OutAt.Z, LowestCamera(OutAt));
	OutLook = (Hips + Facing.RotateVector(View.LookAt) - OutAt).Rotation();
}

void EntranceCameras::SetFromView(FEntranceView& View, bool bFollow, float Start, float Time, const FEntrancePath& Path, const FVector& Location, float Yaw, const FVector& At, const FRotator& Look)
{
	const FRotator Facing(0.f, Yaw, 0.f);
	const FVector Hips = Path.At(Time, Location, Yaw);
	const FVector Direction = Look.Vector();
	const float Distance = FMath::Max(50.f, FVector::DotProduct(Hips - At, Direction));
	View.Position = Facing.UnrotateVector(At - (bFollow ? Hips : Path.At(Start, Location, Yaw)));
	View.LookAt = Facing.UnrotateVector(At + Direction * Distance - Hips);
}

float EntranceCameras::FieldOfView(float Lens)
{
	return FMath::RadiansToDegrees(2.f * FMath::Atan(23.76f / (2.f * FMath::Max(1.f, Lens))));
}

ULevelSequence* EntranceCameras::Build(const FString& Folder, const FString& Name, const UAnimSequence* Anim, const FVector& Location, float Yaw, const FEntranceCameras& Wanted, TArray<FString>& Log)
{
	const float Seconds = Anim ? Anim->SequenceLength : 0.f;
	if (Seconds <= 0.f)
	{
		Log.Add(TEXT("ERROR: the animation is empty, so there is nothing to make a sequence for."));
		return nullptr;
	}
	FEntranceCameras Cameras = Wanted;
	if (Cameras.Shots.Num() == 0)
	{
		Cameras.Shots = DefaultShots(Seconds);
	}
	UPackage* Package = CreatePackage(*(Folder / Name));
	Package->FullyLoad();
	ULevelSequence* Sequence = NewObject<ULevelSequence>(Package, *Name, RF_Public | RF_Standalone | RF_Transactional);
	Sequence->Initialize();
	Sequence->GetMovieScene()->SetDisplayRate(FFrameRate(60, 1));
	SetLength(Sequence->GetMovieScene(), Seconds);
	if (!AddCameras(Sequence, Anim, Location, Yaw, Cameras.Shots, Log))
	{
		Sequence->ClearFlags(RF_Public | RF_Standalone);
		Sequence->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		return nullptr;
	}
	const bool bFades = AddFades(Sequence, Seconds, Cameras, Log);
	Remember(Sequence, StateText(Cameras, Location, Yaw, Seconds));

	FAssetRegistryModule::AssetCreated(Sequence);
	Log.Add(FString::Printf(TEXT("made %s: %.2f s, %d shots%s"), *Name, Seconds, Cameras.Shots.Num(), bFades ? TEXT(", fade in and out") : TEXT("")));
	return Sequence;
}

bool EntranceCameras::Read(const ULevelSequence* Sequence, FEntranceCameras& Out)
{
	Out = FEntranceCameras();
	const FString* State = Sequence ? Sequence->GetOutermost()->GetMetaData()->FindValue(Sequence, ShotsKey) : nullptr;
	TArray<FString> Parts;
	if (!State || State->ParseIntoArrayWS(Parts) < 17)
	{
		return false;
	}
	const int32 Version = FCString::Atoi(*Parts[0]);
	const int32 Size = Version == 2 ? 18 : 9;
	if (Version < 1 || Version > 2 || (Parts.Num() - 8) % Size != 0)
	{
		return false;
	}
	const auto Number = [&Parts](int32 Index) { return FCString::Atof(*Parts[Index]); };
	const auto ReadView = [&Number](int32 Index)
	{
		FEntranceView View;
		View.Position = FVector(Number(Index), Number(Index + 1), Number(Index + 2));
		View.LookAt = FVector(Number(Index + 3), Number(Index + 4), Number(Index + 5));
		View.Lens = Number(Index + 6);
		return View;
	};
	Out.FadeIn = Number(1);
	Out.FadeOut = Number(2);
	for (int32 i = 8; i < Parts.Num(); i += Size)
	{
		FEntranceShot Shot;
		Shot.Seconds = Number(i);
		Shot.From = ReadView(i + 1);
		Shot.bFollow = Number(i + 8) > 0.5f;
		Shot.To = Shot.From;
		if (Version == 2)
		{
			Shot.To = ReadView(i + 9);
			Shot.bMoves = Number(i + 16) > 0.5f;
			Shot.bSoft = Number(i + 17) > 0.5f;
		}
		Out.Shots.Add(Shot);
	}
	Out.bKnown = true;
	return true;
}

bool EntranceCameras::Update(ULevelSequence* Sequence, const UAnimSequence* Anim, const FVector& Location, float Yaw, const FEntranceCameras& Cameras, TArray<FString>& Log)
{
	if (!Sequence || !Anim || !Cameras.bKnown || Cameras.Shots.Num() == 0)
	{
		return false;
	}
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	const float Seconds = Anim->SequenceLength;
	const FString State = StateText(Cameras, Location, Yaw, Seconds);
	UMetaData* Meta = Sequence->GetOutermost()->GetMetaData();
	const FString* OldState = Meta->FindValue(Sequence, ShotsKey);
	const FString* OldMark = Meta->FindValue(Sequence, MarkKey);
	if (OldState && *OldState == State)
	{
		return false;
	}
	if (!OldState || !OldMark || *OldMark != Fingerprint(MovieScene))
	{
		const FText Question = FText::FromString(FString::Printf(TEXT("%s\n\nReplace the cameras in %s with the shots of this window?"),
			OldState ? TEXT("The cameras were changed in Sequencer. Those changes will be lost.") : TEXT("The cameras in this sequence weren't made with this window. They will be removed."), *Sequence->GetName()));
		if (FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, Question) != EAppReturnType::Yes)
		{
			Log.Add(TEXT("The cameras in the sequence were left as they are."));
			return false;
		}
	}
	if (UAssetEditorSubsystem* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
	{
		Editors->CloseAllEditorsForAsset(Sequence);
	}

	Sequence->Modify();
	MovieScene->Modify();
	MovieScene->RemoveCameraCutTrack();
	TArray<FGuid> Old;
	for (int32 i = 0; i < MovieScene->GetSpawnableCount(); ++i)
	{
		if (IsCamera(MovieScene->GetSpawnable(i)))
		{
			Old.Add(MovieScene->GetSpawnable(i).GetGuid());
		}
	}
	for (const FGuid& Guid : Old)
	{
		for (int32 i = MovieScene->GetPossessableCount() - 1; i >= 0; --i)
		{
			const FGuid Child = MovieScene->GetPossessable(i).GetGuid();
			if (MovieScene->GetPossessable(i).GetParent() == Guid)
			{
				static_cast<UMovieSceneSequence*>(Sequence)->UnbindPossessableObjects(Child);
				MovieScene->RemovePossessable(Child);
			}
		}
		MovieScene->RemoveSpawnable(Guid);
	}
	SetLength(MovieScene, Seconds);
	if (!AddCameras(Sequence, Anim, Location, Yaw, Cameras.Shots, Log))
	{
		return false;
	}
	UpdateFades(Sequence, Seconds, Cameras, Log);
	Remember(Sequence, State);
	Log.Add(FString::Printf(TEXT("%s: %.2f s, %d shots"), *Sequence->GetName(), Seconds, Cameras.Shots.Num()));
	return true;
}
