#pragma once

#include "CoreMinimal.h"
#include "AEWPreview.h"
#include "EntranceMakerCore.h"
#include "UObject/StrongObjectPtr.h"

class SHorizontalBox;

class SEntrancePreview : public SAEWPreview
{
public:
	SLATE_BEGIN_ARGS(SEntrancePreview) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const FEntranceRequest* InRequest);

	void SetAnimations(const TArray<UAnimSequence*>& InAnims);
	void SetModel(USkeletalMesh* InMesh);
	void SetThroughCameras(bool bInThrough) { bThroughCameras = bInThrough; }
	TSharedRef<SWidget> MakeTimeline();

	bool IsThroughCameras() const { return bThroughCameras && Request->Cameras.Shots.Num() > 0; }
	const FEntrancePath& GetPath() const { return Path; }
	FEntranceCamera GetView() const;

	virtual bool IsReady() const override { return Anims[0].IsValid(); }
	virtual void OnTouched() override { bThroughCameras = false; }
	virtual void DrawLabels(FViewport& InViewport, FSceneView& View, FCanvas& Canvas) override;

protected:
	virtual void MakeScene() override;
	virtual void Update() override;
	virtual void PopulateViewportOverlays(TSharedRef<SOverlay> Overlay) override;
	virtual FText GetEmptyText() const override;

private:
	void RefreshStrip();
	float FadeAmount() const;
	FText GetTimeText() const;

	const FEntranceRequest* Request = nullptr;
	TSharedPtr<SHorizontalBox> Strip;
	TStrongObjectPtr<UAnimSequence> Anims[FEntranceRequest::MaxWrestlers];
	TWeakObjectPtr<USkeletalMesh> Mesh;
	USkeletalMeshComponent* Wrestlers[FEntranceRequest::MaxWrestlers] = {};
	FEntrancePath Path;
	bool bThroughCameras = true;
	float Lens = 25.f;
	int32 StripCount = -1;
};
