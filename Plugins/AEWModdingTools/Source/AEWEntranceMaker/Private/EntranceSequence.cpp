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

	struct FViewValues
	{
		float Values[7];
	};

	float Glide(const TArray<float>& Times, const TArray<FViewValues>& Points, int32 Value, float Time, bool bSoft, bool bHeld)
	{
		const int32 Num = Points.Num();
		if (Num == 1 || Time <= Times[0])
		{
			return Points[0].Values[Value];
		}
		if (Time >= Times.Last())
		{
			return Points.Last().Values[Value];
		}
		int32 Part = 0;
		while (Part + 2 < Num && Time >= Times[Part + 1])
		{
			++Part;
		}
		const auto Slope = [&](int32 i) { return (Points[i + 1].Values[Value] - Points[i].Values[Value]) / (Times[i + 1] - Times[i]); };
		const auto Speed = [&](int32 i)
		{
			if (i == 0)
			{
				return bSoft ? 0.f : Slope(0);
			}
			if (i == Num - 1)
			{
				return bSoft || bHeld ? 0.f : Slope(Num - 2);
			}
			const float Before = Slope(i - 1);
			const float After = Slope(i);
			return Before * After <= 0.f ? 0.f : 2.f * Before * After / (Before + After);
		};
		const float Length = Times[Part + 1] - Times[Part];
		return FMath::CubicInterp(Points[Part].Values[Value], Speed(Part) * Length, Points[Part + 1].Values[Value], Speed(Part + 1) * Length, (Time - Times[Part]) / Length);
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

	void AddZoom(ULevelSequence* Sequence, const FGuid& CameraGuid, AActor& Camera, UCineCameraComponent& Lens, const TArray<FFrameNumber>& Times, const TArray<float>& Values)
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
		Channel->SetDefault(Values[0]);
		for (int32 i = 0; i < Times.Num(); ++i)
		{
			Channel->AddCubicKey(Times[i], Values[i]);
		}
		Channel->AutoSetTangents();
	}

	FGuid AddCamera(ULevelSequence* Sequence, UObject* Source, const FString& Name, const TArray<FEntranceShot>& Shots, int32 Index, float Start, float End, float Seconds, const FEntrancePath& Path, const FVector& Location, float Yaw)
	{
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		const FGuid Guid = AddSpawnable(Sequence, Source, *Name);
		FMovieSceneSpawnable* Spawnable = Guid.IsValid() ? MovieScene->FindSpawnable(Guid) : nullptr;
		if (!Spawnable)
		{
			return FGuid();
		}
		UObject* Template = Spawnable->GetObjectTemplate();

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
		const int32 Steps = FMath::Max(1, FMath::CeilToInt((End - Start) / (EntranceCameras::IsMoving(Shots, Index) ? KeyStep * 0.5f : KeyStep)));
		TArray<FFrameNumber> Times;
		TArray<float> Lenses;
		bool bZoom = false;
		float LastYaw = 0.f;
		for (int32 i = 0; i <= Steps; ++i)
		{
			const float Time = FMath::Lerp(Start, End, float(i) / Steps);
			const FEntranceCamera View = EntranceCameras::Place(Shots, Index, Time, Seconds, Path, Location, Yaw);
			const float Turn = i == 0 ? View.Look.Yaw : LastYaw + FMath::FindDeltaAngleDegrees(LastYaw, View.Look.Yaw);
			LastYaw = Turn;
			Times.Add(Tick.AsFrameNumber(Time));
			Lenses.Add(View.Lens);
			bZoom |= !FMath::IsNearlyEqual(View.Lens, Lenses[0], 0.01f);
			const float Values[] = { View.At.X, View.At.Y, View.At.Z, 0.f, View.Look.Pitch, Turn };
			for (int32 c = 0; c < 6; ++c)
			{
				Channels[c]->AddCubicKey(Times.Last(), Values[c]);
			}
		}
		for (int32 c = 0; c < 6; ++c)
		{
			Channels[c]->AutoSetTangents();
		}
		if (ACineCameraActor* Camera = Cast<ACineCameraActor>(Template))
		{
			UCineCameraComponent* Lens = Camera->GetCineCameraComponent();
			Lens->CurrentFocalLength = Lenses[0];
			Lens->FocusSettings.FocusMethod = ECameraFocusMethod::Disable;
			if (bZoom)
			{
				AddZoom(Sequence, Guid, *Camera, *Lens, Times, Lenses);
			}
		}
		return Guid;
	}

	bool IsCamera(const FMovieSceneSpawnable& Spawnable)
	{
		return Spawnable.GetObjectTemplate() && Spawnable.GetObjectTemplate()->IsA<ACameraActor>();
	}

	bool AddCameras(ULevelSequence* Sequence, const TArray<UAnimSequence*>& Anims, const FVector& Location, float Yaw, const TArray<FEntranceShot>& Shots, bool bPlain, TArray<FString>& Log)
	{
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		const float Seconds = EntranceCameras::Length(Anims);
		FEntrancePath Path;
		if (!Path.Load(Anims))
		{
			Log.Add(TEXT("warning: could not follow the wrestler in the animation, so the cameras stay at the start."));
		}
		UObject* Source = bPlain ? nullptr : LoadObject<UBlueprint>(nullptr, CameraPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Source)
		{
			if (!bPlain)
			{
				Log.Add(TEXT("warning: BP_CutsceneCamera isn't in the project; plain cameras are used."));
			}
			Source = ACineCameraActor::StaticClass();
		}
		UMovieSceneCameraCutTrack* Cuts = CastChecked<UMovieSceneCameraCutTrack>(MovieScene->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass()));
		const FFrameRate Tick = MovieScene->GetTickResolution();
		for (int32 i = 0; i < Shots.Num(); i = EntranceCameras::LastOf(Shots, i) + 1)
		{
			const float Start = EntranceCameras::StartOf(Shots, i);
			const float End = EntranceCameras::EndOf(Shots, EntranceCameras::LastOf(Shots, i), Seconds);
			if (End - Start < 0.05f)
			{
				Log.Add(FString::Printf(TEXT("warning: shot %d starts after the end of the animation, so it is left out."), i + 1));
				continue;
			}
			const bool bLast = End >= Seconds - 0.05f;
			const FGuid Guid = AddCamera(Sequence, Source, FString::Printf(TEXT("Shot %d"), i + 1), Shots, i, Start, End, Seconds, Path, Location, Yaw);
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
		const bool bJoined = Cameras.Shots.ContainsByPredicate([](const FEntranceShot& Shot) { return Shot.bJoined; });
		const bool bMoves = bJoined || Cameras.Shots.ContainsByPredicate([](const FEntranceShot& Shot) { return Shot.bMoves; });
		FString Out = FString::Printf(TEXT("%d %.3f %.3f %.3f %.3f %.3f %.3f %.3f"), bJoined ? 3 : bMoves ? 2 : 1, Cameras.FadeIn, Cameras.FadeOut, Location.X, Location.Y, Location.Z, Yaw, Seconds);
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
			if (bJoined)
			{
				Out += Shot.bJoined ? TEXT(" 1") : TEXT(" 0");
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

bool FEntrancePath::Load(const TArray<UAnimSequence*>& Anims)
{
	Points.Reset();
	Shift = FVector::ZeroVector;
	TArray<TArray<FVector>> Paths;
	int32 Count = 0;
	for (const UAnimSequence* Anim : Anims)
	{
		TArray<FVector> Path;
		if (!Anim || !HipsPath(Anim, Path))
		{
			return false;
		}
		Count = FMath::Max(Count, Path.Num());
		Paths.Add(MoveTemp(Path));
	}
	for (int32 i = 0; i < Count; ++i)
	{
		FVector Sum = FVector::ZeroVector;
		for (const TArray<FVector>& Path : Paths)
		{
			Sum += Path[FMath::Min(i, Path.Num() - 1)];
		}
		Points.Add(Sum / Paths.Num());
	}
	return Points.Num() > 0;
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
	return Location + FRotator(0.f, Yaw, 0.f).RotateVector(Point + Shift);
}

float EntranceCameras::Length(const TArray<UAnimSequence*>& Anims)
{
	float Seconds = 0.f;
	for (const UAnimSequence* Anim : Anims)
	{
		Seconds = FMath::Max(Seconds, Anim ? Anim->SequenceLength : 0.f);
	}
	return Seconds;
}

TArray<FEntranceShot> EntranceCameras::DefaultShots(float Seconds, int32 Wrestlers)
{
	const float Room = 1.f + 0.35f * FMath::Clamp(Wrestlers - 1, 0, 2);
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
		Shot.From.Position.X *= Room;
		Shot.From.Position.Y *= Room;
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

int32 EntranceCameras::FirstOf(const TArray<FEntranceShot>& Shots, int32 Index)
{
	while (Index > 0 && Shots[Index].bJoined)
	{
		--Index;
	}
	return Index;
}

int32 EntranceCameras::LastOf(const TArray<FEntranceShot>& Shots, int32 Index)
{
	while (Index + 1 < Shots.Num() && Shots[Index + 1].bJoined)
	{
		++Index;
	}
	return Index;
}

bool EntranceCameras::IsMoving(const TArray<FEntranceShot>& Shots, int32 Index)
{
	const int32 Last = LastOf(Shots, Index);
	return FirstOf(Shots, Index) != Last || Shots[Last].bMoves;
}

FEntranceCamera EntranceCameras::Place(const TArray<FEntranceShot>& Shots, int32 Index, float Time, float Seconds, const FEntrancePath& Path, const FVector& Location, float Yaw)
{
	const FRotator Facing(0.f, Yaw, 0.f);
	const FVector Hips = Path.At(Time, Location, Yaw);
	const int32 First = FirstOf(Shots, Index);
	const int32 Last = LastOf(Shots, Index);

	TArray<float> Times;
	TArray<FViewValues> Points;
	bool bAround = true;
	const auto AddPoint = [&](const FEntranceShot& Shot, const FEntranceView& View, float Anchor, float At)
	{
		if (Times.Num() > 0 && At - Times.Last() < 0.01f)
		{
			return;
		}
		const FVector Position = View.Position + (Shot.bFollow ? FVector::ZeroVector : Facing.UnrotateVector(Path.At(Anchor, Location, Yaw) - Hips));
		bAround &= Shot.bFollow && Position.Size2D() > 20.f;
		Times.Add(At);
		Points.Add({ { Position.X, Position.Y, Position.Z, View.LookAt.X, View.LookAt.Y, View.LookAt.Z, View.Lens } });
	};
	for (int32 i = First; i <= Last; ++i)
	{
		const float Start = StartOf(Shots, i);
		if (i == First || Start < Seconds)
		{
			AddPoint(Shots[i], Shots[i].From, Start, Start);
		}
	}
	const bool bHeld = !Shots[Last].bMoves;
	if (!bHeld)
	{
		AddPoint(Shots[Last], Shots[Last].To, StartOf(Shots, Last), EndOf(Shots, Last, Seconds));
	}
	if (bAround)
	{
		for (int32 i = 0; i < Points.Num(); ++i)
		{
			float* Values = Points[i].Values;
			const float Radius = FMath::Sqrt(Values[0] * Values[0] + Values[1] * Values[1]);
			const float Angle = FMath::RadiansToDegrees(FMath::Atan2(Values[1], Values[0]));
			Values[0] = Radius;
			Values[1] = i == 0 ? Angle : Points[i - 1].Values[1] + FMath::FindDeltaAngleDegrees(Points[i - 1].Values[1], Angle);
		}
	}

	FViewValues Now;
	for (int32 i = 0; i < 7; ++i)
	{
		Now.Values[i] = Glide(Times, Points, i, Time, Shots[First].bSoft, bHeld);
	}
	FVector Position(Now.Values[0], Now.Values[1], Now.Values[2]);
	if (bAround)
	{
		const float Angle = FMath::DegreesToRadians(Now.Values[1]);
		Position.X = FMath::Cos(Angle) * Now.Values[0];
		Position.Y = FMath::Sin(Angle) * Now.Values[0];
	}
	FEntranceCamera Out;
	Out.At = Hips + Facing.RotateVector(Position);
	Out.At.Z = FMath::Max(Out.At.Z, LowestCamera(Out.At));
	Out.Look = (Hips + Facing.RotateVector(FVector(Now.Values[3], Now.Values[4], Now.Values[5])) - Out.At).Rotation();
	Out.Lens = Now.Values[6];
	return Out;
}

FEntranceView EntranceCameras::MakeView(const FEntranceCamera& Camera, bool bFollow, float Start, float Time, const FEntrancePath& Path, const FVector& Location, float Yaw)
{
	const FRotator Facing(0.f, Yaw, 0.f);
	const FVector Hips = Path.At(Time, Location, Yaw);
	const FVector Direction = Camera.Look.Vector();
	const float Distance = FMath::Max(50.f, FVector::DotProduct(Hips - Camera.At, Direction));
	FEntranceView View;
	View.Position = Facing.UnrotateVector(Camera.At - (bFollow ? Hips : Path.At(Start, Location, Yaw)));
	View.LookAt = Facing.UnrotateVector(Camera.At + Direction * Distance - Hips);
	View.Lens = Camera.Lens;
	return View;
}

float EntranceCameras::FieldOfView(float Lens)
{
	return FMath::RadiansToDegrees(2.f * FMath::Atan(23.76f / (2.f * FMath::Max(1.f, Lens))));
}

ULevelSequence* EntranceCameras::Build(const FString& Folder, const FString& Name, const TArray<UAnimSequence*>& Anims, const FVector& Location, float Yaw, const FEntranceCameras& Wanted, TArray<FString>& Log)
{
	const float Seconds = Length(Anims);
	if (Seconds <= 0.f)
	{
		Log.Add(TEXT("ERROR: the animation is empty, so there is nothing to make a sequence for."));
		return nullptr;
	}
	FEntranceCameras Cameras = Wanted;
	if (Cameras.Shots.Num() == 0)
	{
		Cameras.Shots = DefaultShots(Seconds, Anims.Num());
	}
	UPackage* Package = CreatePackage(*(Folder / Name));
	Package->FullyLoad();
	ULevelSequence* Sequence = NewObject<ULevelSequence>(Package, *Name, RF_Public | RF_Standalone | RF_Transactional);
	Sequence->Initialize();
	Sequence->GetMovieScene()->SetDisplayRate(FFrameRate(60, 1));
	SetLength(Sequence->GetMovieScene(), Seconds);
	if (!AddCameras(Sequence, Anims, Location, Yaw, Cameras.Shots, Cameras.bInRing, Log))
	{
		Sequence->ClearFlags(RF_Public | RF_Standalone);
		Sequence->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		return nullptr;
	}
	const bool bFades = !Cameras.bInRing && AddFades(Sequence, Seconds, Cameras, Log);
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
	const int32 Size = Version == 3 ? 19 : Version == 2 ? 18 : 9;
	if (Version < 1 || Version > 3 || (Parts.Num() - 8) % Size != 0)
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
		if (Version >= 2)
		{
			Shot.To = ReadView(i + 9);
			Shot.bMoves = Number(i + 16) > 0.5f;
			Shot.bSoft = Number(i + 17) > 0.5f;
		}
		Shot.bJoined = Version == 3 && Out.Shots.Num() > 0 && Number(i + 18) > 0.5f;
		Out.Shots.Add(Shot);
	}
	Out.bKnown = true;
	return true;
}

bool EntranceCameras::Update(ULevelSequence* Sequence, const TArray<UAnimSequence*>& Anims, const FVector& Location, float Yaw, const FEntranceCameras& Cameras, bool bNewPath, TArray<FString>& Log)
{
	if (!Sequence || Length(Anims) <= 0.f || !Cameras.bKnown || Cameras.Shots.Num() == 0)
	{
		return false;
	}
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	const float Seconds = Length(Anims);
	const FString State = StateText(Cameras, Location, Yaw, Seconds);
	UMetaData* Meta = Sequence->GetOutermost()->GetMetaData();
	const FString* OldState = Meta->FindValue(Sequence, ShotsKey);
	const FString* OldMark = Meta->FindValue(Sequence, MarkKey);
	if (!bNewPath && OldState && *OldState == State)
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
	if (!AddCameras(Sequence, Anims, Location, Yaw, Cameras.Shots, Cameras.bInRing, Log))
	{
		return false;
	}
	if (!Cameras.bInRing)
	{
		UpdateFades(Sequence, Seconds, Cameras, Log);
	}
	Remember(Sequence, State);
	Log.Add(FString::Printf(TEXT("%s: %.2f s, %d shots"), *Sequence->GetName(), Seconds, Cameras.Shots.Num()));
	return true;
}
