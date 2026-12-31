#include "SEntrancePreview.h"

#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "EditorStyleSet.h"
#include "EditorViewportClient.h"
#include "Engine/SkeletalMesh.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AEWEntranceMaker"

void SEntrancePreview::Construct(const FArguments& InArgs, const FEntranceRequest* InRequest)
{
	Request = InRequest;
	Start(FVector(1700.f, 500.f, 350.f), FRotator(-10.f, -25.f, 0.f));
}

void SEntrancePreview::MakeScene()
{
	const FLinearColor Walkway(0.1f, 0.1f, 0.12f);
	AddBlock(FVector(800.f, 0.f, -110.f), FVector(6000.f, 5000.f, 20.f), FRotator::ZeroRotator, FLinearColor(0.03f, 0.03f, 0.035f));
	AddBlock(FVector(2737.f, 0.f, -8.5f), FVector(732.f, 1585.f, 183.f), FRotator::ZeroRotator, Walkway);
	const FVector Top(2371.4f, 0.f, 82.9f);
	const FVector Foot(1030.f, 0.f, -95.7f);
	const FRotator Slope = (Top - Foot).Rotation();
	AddBlock((Top + Foot) * 0.5f - Slope.RotateVector(FVector(0.f, 0.f, 5.f)), FVector((Top - Foot).Size(), 427.f, 10.f), Slope, Walkway);
	AddRing(FVector::ZeroVector);
	Wrestler = AddWrestler();
}

FText SEntrancePreview::GetEmptyText() const
{
	return LOCTEXT("NoPreview", "Make an entrance or click one in the list to see it here.");
}

void SEntrancePreview::PopulateViewportOverlays(TSharedRef<SOverlay> Overlay)
{
	Overlay->AddSlot()
	[
		SNew(SImage)
		.Visibility(EVisibility::HitTestInvisible)
		.Image(FEditorStyle::GetBrush("WhiteBrush"))
		.ColorAndOpacity_Lambda([this]() { return FSlateColor(FLinearColor(0.f, 0.f, 0.f, FadeAmount())); })
	];
	SAEWPreview::PopulateViewportOverlays(Overlay);
}

void SEntrancePreview::SetModel(USkeletalMesh* InMesh)
{
	Mesh = InMesh;
	if (Anim.IsValid())
	{
		Show(Wrestler, InMesh, Anim.Get());
	}
}

void SEntrancePreview::SetAnimation(UAnimSequence* InAnim)
{
	Anim.Reset(InAnim);
	Seconds = InAnim ? InAnim->SequenceLength : 0.f;
	Time = 0.f;
	bPlaying = false;
	bThroughCameras = true;
	Path.Load(InAnim);
	Show(Wrestler, Mesh.Get(), InAnim);
}

float SEntrancePreview::FadeAmount() const
{
	const FEntranceCameras& Cameras = Request->Cameras;
	if (!IsReady() || !IsThroughCameras())
	{
		return 0.f;
	}
	const float In = Cameras.FadeIn > 0.f ? 1.f - Time / Cameras.FadeIn : 0.f;
	const float Out = Cameras.FadeOut > 0.f ? 1.f - (Seconds - Time) / Cameras.FadeOut : 0.f;
	return FMath::Clamp(FMath::Max(In, Out), 0.f, 1.f);
}

void SEntrancePreview::Update()
{
	RefreshStrip();
	if (!IsReady())
	{
		return;
	}
	Wrestler->SetWorldLocationAndRotation(Request->Location, FRotator(0.f, Request->Yaw - 90.f, 0.f));
	Wrestler->SetPosition(Time, false);

	const TArray<FEntranceShot>& Shots = Request->Cameras.Shots;
	if (Shots.Num() > 0 && Client.IsValid())
	{
		const int32 Index = EntranceCameras::ShotAt(Shots, Time);
		const float Start = EntranceCameras::StartOf(Shots, Index);
		const float End = EntranceCameras::EndOf(Shots, Index, Seconds);
		Client->ViewFOV = EntranceCameras::FieldOfView(EntranceCameras::ViewAt(Shots[Index], Start, End, Time).Lens);
		if (bThroughCameras)
		{
			FVector At;
			FRotator Look;
			EntranceCameras::Place(Shots[Index], Start, End, Time, Path, Request->Location, Request->Yaw, At, Look);
			Client->SetViewLocation(At);
			Client->SetViewRotation(Look);
		}
	}
}

void SEntrancePreview::RefreshStrip()
{
	const int32 Count = Request->Cameras.Shots.Num();
	if (!Strip.IsValid() || StripCount == Count)
	{
		return;
	}
	StripCount = Count;
	Strip->ClearChildren();
	for (int32 i = 0; i < Count; ++i)
	{
		const auto Width = [this, i]()
		{
			const TArray<FEntranceShot>& Shots = Request->Cameras.Shots;
			return Shots.IsValidIndex(i) ? FMath::Max(0.01f, EntranceCameras::EndOf(Shots, i, Seconds) - EntranceCameras::StartOf(Shots, i)) : 0.01f;
		};
		Strip->AddSlot().FillWidth(TAttribute<float>::Create(TAttribute<float>::FGetter::CreateLambda(Width))).Padding(1.f, 0.f)
		[
			SNew(SButton)
			.HAlign(HAlign_Center)
			.ContentPadding(FMargin(0.f, 1.f))
			.ButtonColorAndOpacity_Lambda([this, i]()
			{
				return EntranceCameras::ShotAt(Request->Cameras.Shots, Time) == i ? FLinearColor(0.2f, 0.6f, 1.f) : FLinearColor(0.5f, 0.5f, 0.5f);
			})
			.ToolTipText(LOCTEXT("ShotTip", "Go to this shot."))
			.OnClicked_Lambda([this, i]()
			{
				SetTime(EntranceCameras::StartOf(Request->Cameras.Shots, i) + 0.001f);
				SetThroughCameras(true);
				return FReply::Handled();
			})
			[
				SNew(STextBlock).Text(FText::AsNumber(i + 1))
			]
		];
	}
}

FText SEntrancePreview::GetTimeText() const
{
	return FText::FromString(FString::Printf(TEXT("%.1f / %.1f s"), Time, Seconds));
}

TSharedRef<SWidget> SEntrancePreview::MakeTimeline()
{
	const TAttribute<bool> Ready = TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return IsReady(); }));
	return SNew(SVerticalBox)
		.IsEnabled(Ready)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
		[
			SNew(SSlider)
			.Value_Lambda([this]() { return Seconds > 0.f ? Time / Seconds : 0.f; })
			.OnValueChanged_Lambda([this](float Value) { bPlaying = false; SetTime(Value * Seconds); })
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
		[
			SAssignNew(Strip, SHorizontalBox)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				SNew(SButton)
				.Text_Lambda([this]() { return bPlaying ? LOCTEXT("Pause", "Pause") : LOCTEXT("Play", "Play"); })
				.ToolTipText(LOCTEXT("PlayTip", "Play or pause the preview."))
				.OnClicked_Lambda([this]() { TogglePlay(); return FReply::Handled(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
			[
				SNew(SButton)
				.Text_Lambda([this]() { return IsThroughCameras() ? LOCTEXT("FreeView", "Free view") : LOCTEXT("ShotView", "Shot view"); })
				.ToolTipText(LOCTEXT("ViewTip", "Look through the shots, or fly around with the right mouse button and WASD."))
				.OnClicked_Lambda([this]() { SetThroughCameras(!bThroughCameras); return FReply::Handled(); })
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(this, &SEntrancePreview::GetTimeText)
			]
		];
}

#undef LOCTEXT_NAMESPACE
