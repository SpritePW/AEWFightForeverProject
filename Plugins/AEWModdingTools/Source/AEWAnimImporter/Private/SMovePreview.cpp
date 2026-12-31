#include "SMovePreview.h"

#include "AEWToolUI.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "EditorStyleSet.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/DrawElements.h"
#include "SceneView.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AEWAnimImporter"

class SMoveMarks : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMoveMarks) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, SMovePreview* InPreview)
	{
		Preview = InPreview;
		SetToolTipText(LOCTEXT("MarksTip", "Drag to move through the animation. Red = hit, blue = sounds."));
	}

	virtual FVector2D ComputeDesiredSize(float) const override
	{
		return FVector2D(100.f, 22.f);
	}

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override
	{
		const FVector2D Size = Geometry.GetLocalSize();
		const auto Box = [&](float X, float Width, float Top, const FLinearColor& Color)
		{
			FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(FVector2D(FMath::Clamp(X, 0.f, FMath::Max(0.f, Size.X - Width)), Top), FVector2D(Width, Size.Y - Top)),
				FEditorStyle::GetBrush("WhiteBrush"), ESlateDrawEffect::None, Color);
			++Layer;
		};
		Box(0.f, Size.X, 0.f, FLinearColor(0.02f, 0.02f, 0.02f));
		if (Preview->IsReady())
		{
			for (const int32 Frame : Preview->SoundFrames())
			{
				Box(Preview->PlaceOf(Frame) * Size.X - 1.f, 2.f, Size.Y * 0.5f, FLinearColor(0.1f, 0.4f, 1.f));
			}
			if (Preview->GetHitFrame() >= 0)
			{
				Box(Preview->PlaceOf(Preview->GetHitFrame()) * Size.X - 1.5f, 3.f, 0.f, FLinearColor(0.9f, 0.05f, 0.05f));
			}
			Box(Preview->GetTime() / Preview->GetSeconds() * Size.X - 1.f, 2.f, 0.f, FLinearColor::White);
		}
		return Layer;
	}

	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (Event.GetEffectingButton() != EKeys::LeftMouseButton || !Preview->IsReady())
		{
			return FReply::Unhandled();
		}
		Move(Geometry, Event);
		return FReply::Handled().CaptureMouse(AsShared());
	}

	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		if (!HasMouseCapture())
		{
			return FReply::Unhandled();
		}
		Move(Geometry, Event);
		return FReply::Handled();
	}

	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override
	{
		return HasMouseCapture() ? FReply::Handled().ReleaseMouseCapture() : FReply::Unhandled();
	}

private:
	void Move(const FGeometry& Geometry, const FPointerEvent& Event)
	{
		Preview->Scrub(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()).X / FMath::Max(1.f, float(Geometry.GetLocalSize().X)));
	}

	SMovePreview* Preview = nullptr;
};

void SMovePreview::Construct(const FArguments& InArgs, FAnimImportRequest* InRequest)
{
	Request = InRequest;
	bRepeat = true;
	const FVector At(280.f, 230.f, 170.f);
	Start(At, (FVector(0.f, 0.f, 80.f) - At).Rotation());
}

void SMovePreview::MakeScene()
{
	AddBlock(FVector(0.f, 0.f, -113.f), FVector(3000.f, 3000.f, 20.f), FRotator::ZeroRotator, FLinearColor(0.03f, 0.03f, 0.035f));
	AddRing(FVector(0.f, 0.f, -3.f));
	for (USkeletalMeshComponent*& Wrestler : Wrestlers)
	{
		Wrestler = AddWrestler();
	}
}

FText SMovePreview::GetEmptyText() const
{
	return LOCTEXT("NoPreview", "Make a move or click one in the list to see it here.");
}

float SMovePreview::GetSpeed() const
{
	return FMath::Clamp(Request->PlayRate, 0.1f, 5.f);
}

int32 SMovePreview::RoleIn(int32 Index, int32 Part) const
{
	static const int32 Firsts[Groups] = { EMoveRole::Attacker, EMoveRole::ReversalAttacker, EMoveRole::ConnectAttacker };
	const int32 Role = Firsts[Index] + Part;
	return Index == 2 && Part == 2 ? int32(EMoveRole::None) : Role;
}

UAnimSequence* SMovePreview::AnimOf(int32 Role) const
{
	return Role < EMoveRole::Count ? Anims[Role].Get() : nullptr;
}

bool SMovePreview::HasGroup(int32 Index) const
{
	for (int32 Part = 0; Part < Parts; ++Part)
	{
		if (AnimOf(RoleIn(Index, Part)))
		{
			return true;
		}
	}
	return false;
}

void SMovePreview::SetMove(const FAnimEdit* Edit, USkeletalMesh* InModel, USkeletalMesh* InOpponent)
{
	Model = InModel;
	Opponent = InOpponent;
	for (int32 Role = 0; Role < EMoveRole::Count; ++Role)
	{
		const UAnimMontage* Montage = Edit && Edit->Montages.IsValidIndex(Role) ? Edit->Montages[Role].Get() : nullptr;
		UAnimSequence* Found = nullptr;
		if (Montage && Montage->SlotAnimTracks.Num() > 0 && Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.Num() > 0)
		{
			Found = Cast<UAnimSequence>(Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0].AnimReference);
		}
		Anims[Role].Reset(Found);
	}
	SetGroup(0);
}

void SMovePreview::SetGroup(int32 Index)
{
	Group = Index;
	Time = 0.f;
	Seconds = 0.f;
	bPlaying = false;
	for (int32 Part = 0; Part < Parts; ++Part)
	{
		UAnimSequence* Anim = AnimOf(RoleIn(Group, Part));
		Seconds = FMath::Max(Seconds, Anim ? Anim->SequenceLength : 0.f);
		Show(Wrestlers[Part], Part == 1 ? Opponent.Get() : Model.Get(), Anim);
	}
}

void SMovePreview::Update()
{
	for (int32 Part = 0; Part < Parts && IsReady(); ++Part)
	{
		if (const UAnimSequence* Anim = AnimOf(RoleIn(Group, Part)))
		{
			Wrestlers[Part]->SetPosition(FMath::Min(Time, Anim->SequenceLength), false);
		}
	}
}

int32 SMovePreview::GetFirstRole() const
{
	return RoleIn(Group, 0);
}

int32 SMovePreview::GetFrame() const
{
	return FMath::RoundToInt(Time * FMath::Max(1, Request->Fps));
}

int32 SMovePreview::GetHitFrame() const
{
	return Group == 0 ? Request->Hit.Frame : Group == 1 ? Request->ReversalHitFrame : -1;
}

float SMovePreview::PlaceOf(int32 Frame) const
{
	return Seconds > 0.f ? FMath::Clamp(float(Frame) / FMath::Max(1, Request->Fps) / Seconds, 0.f, 1.f) : 0.f;
}

void SMovePreview::Scrub(float Place)
{
	bPlaying = false;
	const float Fps = FMath::Max(1, Request->Fps);
	SetTime(FMath::RoundToFloat(FMath::Clamp(Place, 0.f, 1.f) * Seconds * Fps) / Fps);
}

TArray<int32> SMovePreview::SoundFrames() const
{
	TArray<int32> Frames;
	for (const FMoveSound& Sound : Request->Sounds)
	{
		for (int32 Part = 0; Part < Parts; ++Part)
		{
			if (RoleIn(Group, Part) == Sound.Role)
			{
				Frames.Add(Sound.Frame);
			}
		}
	}
	return Frames;
}

void SMovePreview::Step(int32 Frames)
{
	bPlaying = false;
	SetTime(float(GetFrame() + Frames) / FMath::Max(1, Request->Fps));
}

void SMovePreview::HitHere()
{
	(Group == 1 ? Request->ReversalHitFrame : Request->Hit.Frame) = GetFrame();
}

FText SMovePreview::GetFrameText() const
{
	const int32 Last = FMath::RoundToInt(Seconds * FMath::Max(1, Request->Fps));
	return FText::FromString(FString::Printf(TEXT("Frame %d / %d   %.2f s in game"), GetFrame(), Last, Time / GetSpeed()));
}

void SMovePreview::PopulateViewportOverlays(TSharedRef<SOverlay> Overlay)
{
	Overlay->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(8.f)
	[
		SNew(STextBlock)
		.Font(FCoreStyle::GetDefaultFontStyle("Bold", 20))
		.ColorAndOpacity(FLinearColor(1.f, 0.15f, 0.1f))
		.Text(LOCTEXT("HitText", "HIT"))
		.Visibility_Lambda([this]()
		{
			const int32 Hit = GetHitFrame();
			return IsReady() && Hit >= 0 && GetFrame() >= Hit && GetFrame() <= Hit + 3 ? EVisibility::HitTestInvisible : EVisibility::Hidden;
		})
	];
	SAEWPreview::PopulateViewportOverlays(Overlay);
}

void SMovePreview::DrawLabels(FViewport& InViewport, FSceneView& View, FCanvas& Canvas)
{
	const FText Names[Parts] = { LOCTEXT("NameA", "Wrestler"), LOCTEXT("NameB", "Opponent"), LOCTEXT("NameC", "Partner") };
	if (!AnimOf(RoleIn(Group, 1)))
	{
		return;
	}
	for (int32 Part = 0; Part < Parts; ++Part)
	{
		if (!AnimOf(RoleIn(Group, Part)))
		{
			continue;
		}
		FVector2D Pixel;
		const FVector Head = Wrestlers[Part]->GetBoneLocation(TEXT("J_Head")) + FVector(0.f, 0.f, 35.f);
		if (View.WorldToPixel(Head, Pixel))
		{
			FCanvasTextItem Item(Pixel / Canvas.GetDPIScale(), Names[Part], GEngine->GetSmallFont(), Part == 1 ? FLinearColor(1.f, 0.6f, 0.2f) : FLinearColor(0.4f, 0.8f, 1.f));
			Item.bCentreX = true;
			Item.EnableShadow(FLinearColor::Black);
			Canvas.DrawItem(Item);
		}
	}
}

TSharedRef<SWidget> SMovePreview::MakeTimeline(TFunction<void()> OnSoundHere)
{
	const auto Ready = [this]() { return IsReady(); };
	const auto GroupButton = [this](int32 Index, const FText& Text)
	{
		return AEWToolUI::ShowIf([this, Index]() { return HasGroup(Index) && (HasGroup(1) || HasGroup(2)); },
			SNew(SCheckBox)
			.Style(FEditorStyle::Get(), "RadioButton")
			.IsChecked_Lambda([this, Index]() { return Group == Index ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this, Index](ECheckBoxState) { SetGroup(Index); })
			[
				SNew(STextBlock).Text(Text)
			]);
	};
	return AEWToolUI::EnableIf(Ready, SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 4)
		[
			SNew(SMoveMarks, this)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				SNew(SButton)
				.Text_Lambda([this]() { return IsPlaying() ? LOCTEXT("Pause", "Pause") : LOCTEXT("Play", "Play"); })
				.ToolTipText(LOCTEXT("PlayTip", "Play or pause at the play speed."))
				.OnClicked_Lambda([this]() { TogglePlay(); return FReply::Handled(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				AEWToolUI::MakeButton(LOCTEXT("Back", "<"), LOCTEXT("BackTip", "One frame back."), [this]() { Step(-1); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				AEWToolUI::MakeButton(LOCTEXT("Forward", ">"), LOCTEXT("ForwardTip", "One frame on."), [this]() { Step(1); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
			[
				AEWToolUI::MakeButton(LOCTEXT("HitHere", "Hit here"), LOCTEXT("HitHereTip", "Make this the hit frame."), [this]() { HitHere(); },
					TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return Group < 2; })))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
			[
				AEWToolUI::MakeButton(LOCTEXT("SoundHere", "Sound here"), LOCTEXT("SoundHereTip", "Add a sound line at this frame."), OnSoundHere)
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(this, &SMovePreview::GetFrameText)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)[ GroupButton(0, LOCTEXT("GroupMove", "Move")) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)[ GroupButton(2, LOCTEXT("GroupConnect", "When it connects")) ]
			+ SHorizontalBox::Slot().AutoWidth()[ GroupButton(1, LOCTEXT("GroupReversal", "Own reversal")) ]
		]);
}

#undef LOCTEXT_NAMESPACE
