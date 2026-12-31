#include "AEWPreview.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EditorViewportClient.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PreviewScene.h"
#include "UObject/Package.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

class FAEWPreviewClient : public FEditorViewportClient
{
public:
	FAEWPreviewClient(FPreviewScene* InScene, const TSharedRef<SAEWPreview>& InOwner, const FVector& At, const FRotator& Look)
		: FEditorViewportClient(nullptr, InScene, InOwner)
		, Owner(&InOwner.Get())
	{
		SetViewMode(VMI_Lit);
		EngineShowFlags.DisableAdvancedFeatures();
		EngineShowFlags.SetEyeAdaptation(false);
		EngineShowFlags.SetGrid(false);
		SetRealtime(true);
		SetViewLocation(At);
		SetViewRotation(Look);
	}

	virtual void Tick(float DeltaSeconds) override
	{
		FEditorViewportClient::Tick(DeltaSeconds);
		if (Owner)
		{
			Owner->Advance(DeltaSeconds);
		}
		if (!GIntraFrameDebuggingGameThread)
		{
			PreviewScene->GetWorld()->Tick(LEVELTICK_All, DeltaSeconds);
		}
	}

	virtual void DrawCanvas(FViewport& InViewport, FSceneView& View, FCanvas& Canvas) override
	{
		FEditorViewportClient::DrawCanvas(InViewport, View, Canvas);
		if (Owner && Owner->IsReady())
		{
			Owner->DrawLabels(InViewport, View, Canvas);
		}
	}

	virtual bool InputKey(FViewport* InViewport, int32 ControllerId, FKey Key, EInputEvent Event, float AmountDepressed, bool bGamepad) override
	{
		if (Owner && Event == IE_Pressed && (Key == EKeys::RightMouseButton || Key == EKeys::LeftMouseButton || Key == EKeys::MiddleMouseButton || Key == EKeys::MouseScrollUp || Key == EKeys::MouseScrollDown))
		{
			Owner->OnTouched();
		}
		return FEditorViewportClient::InputKey(InViewport, ControllerId, Key, Event, AmountDepressed, bGamepad);
	}

	SAEWPreview* Owner = nullptr;
};

SAEWPreview::~SAEWPreview()
{
	if (Client.IsValid())
	{
		StaticCastSharedPtr<FAEWPreviewClient>(Client)->Owner = nullptr;
		Client->Viewport = nullptr;
	}
}

USkeletalMesh* SAEWPreview::FindModel(const FSoftObjectPath& Model, const FSoftObjectPath& SkeletonPath, FString& OutProblem)
{
	USkeletalMesh* Mesh = Cast<USkeletalMesh>(Model.TryLoad());
	USkeleton* Skeleton = Cast<USkeleton>(SkeletonPath.TryLoad());
	if (Mesh && Skeleton && Mesh->GetSkeleton() != Skeleton)
	{
		OutProblem = FString::Printf(TEXT("warning: %s uses another skeleton, so it can't be the preview model."), *Mesh->GetName());
		Mesh = nullptr;
	}
	if (!Mesh && Skeleton)
	{
		Mesh = Skeleton->GetPreviewMesh(true);
	}
	if (!Mesh)
	{
		OutProblem = TEXT("warning: no preview model. Pick one under Settings.");
	}
	return Mesh;
}

void SAEWPreview::Start(const FVector& At, const FRotator& Look)
{
	StartAt = At;
	StartLook = Look;
	Scene = MakeShared<FPreviewScene>(FPreviewScene::ConstructionValues().SetLightRotation(FRotator(-45.f, 150.f, 0.f)));
	MakeScene();
	SEditorViewport::Construct(SEditorViewport::FArguments());
}

TSharedRef<FEditorViewportClient> SAEWPreview::MakeEditorViewportClient()
{
	return MakeShared<FAEWPreviewClient>(Scene.Get(), StaticCastSharedRef<SAEWPreview>(AsShared()), StartAt, StartLook);
}

void SAEWPreview::PopulateViewportOverlays(TSharedRef<SOverlay> Overlay)
{
	Overlay->AddSlot().HAlign(HAlign_Center).VAlign(VAlign_Center)
	[
		SNew(STextBlock)
		.Visibility_Lambda([this]() { return IsReady() ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
		.Text_Lambda([this]() { return GetEmptyText(); })
	];
}

void SAEWPreview::AddBlock(const FVector& Center, const FVector& Size, const FRotator& Rotation, const FLinearColor& Color)
{
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	UStaticMeshComponent* Block = NewObject<UStaticMeshComponent>(GetTransientPackage());
	Block->SetStaticMesh(Cube);
	if (Material)
	{
		UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(Material, Block);
		Paint->SetVectorParameterValue(TEXT("Color"), Color);
		Block->SetMaterial(0, Paint);
	}
	Scene->AddComponent(Block, FTransform(Rotation, Center, Size / 100.f));
}

void SAEWPreview::AddRing(const FVector& Offset)
{
	const FLinearColor Mat(0.45f, 0.45f, 0.45f);
	const FLinearColor Apron(0.02f, 0.02f, 0.05f);
	const FLinearColor Rope(0.6f, 0.6f, 0.6f);
	AddBlock(Offset + FVector(0.f, 0.f, -50.f), FVector(752.f, 752.f, 100.f), FRotator::ZeroRotator, Apron);
	AddBlock(Offset + FVector(0.f, 0.f, 1.5f), FVector(752.f, 752.f, 3.f), FRotator::ZeroRotator, Mat);
	for (const float X : { -345.f, 345.f })
	{
		for (const float Y : { -345.f, 345.f })
		{
			AddBlock(Offset + FVector(X, Y, 20.f), FVector(12.f, 12.f, 240.f), FRotator::ZeroRotator, Apron);
		}
	}
	for (const float Z : { 40.f, 83.f, 126.f })
	{
		for (const float Side : { -312.f, 312.f })
		{
			AddBlock(Offset + FVector(Side, 0.f, Z), FVector(3.f, 624.f, 3.f), FRotator::ZeroRotator, Rope);
			AddBlock(Offset + FVector(0.f, Side, Z), FVector(624.f, 3.f, 3.f), FRotator::ZeroRotator, Rope);
		}
	}
}

USkeletalMeshComponent* SAEWPreview::AddWrestler()
{
	USkeletalMeshComponent* Wrestler = NewObject<USkeletalMeshComponent>(GetTransientPackage());
	Wrestler->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Scene->AddComponent(Wrestler, FTransform::Identity);
	Wrestler->SetBoundsScale(60.f);
	Wrestler->SetVisibility(false);
	return Wrestler;
}

void SAEWPreview::Show(USkeletalMeshComponent* Wrestler, USkeletalMesh* Mesh, UAnimSequence* Anim)
{
	if (Anim && Wrestler->SkeletalMesh != Mesh)
	{
		Wrestler->SetSkeletalMesh(Mesh);
	}
	Wrestler->SetVisibility(Anim != nullptr);
	if (Anim)
	{
		Wrestler->PlayAnimation(Anim, false);
		Wrestler->SetPlayRate(0.f);
	}
	else
	{
		Wrestler->Stop();
		Wrestler->SetAnimation(nullptr);
	}
}

void SAEWPreview::Advance(float DeltaSeconds)
{
	if (bPlaying && IsReady())
	{
		Time += DeltaSeconds * GetSpeed();
		if (Time >= Seconds)
		{
			Time = bRepeat ? 0.f : Seconds;
			bPlaying = bRepeat;
		}
	}
	Update();
}

void SAEWPreview::SetTime(float InTime)
{
	Time = FMath::Clamp(InTime, 0.f, Seconds);
}

void SAEWPreview::TogglePlay()
{
	bPlaying = !bPlaying;
	if (bPlaying && Time >= Seconds - 0.01f)
	{
		Time = 0.f;
	}
}

FVector SAEWPreview::GetViewAt() const
{
	return Client.IsValid() ? Client->GetViewLocation() : FVector::ZeroVector;
}

FRotator SAEWPreview::GetViewLook() const
{
	return Client.IsValid() ? Client->GetViewRotation() : FRotator::ZeroRotator;
}
