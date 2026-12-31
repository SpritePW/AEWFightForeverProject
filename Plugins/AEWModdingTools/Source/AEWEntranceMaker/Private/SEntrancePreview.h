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

	void SetAnimation(UAnimSequence* InAnim);
	void SetModel(USkeletalMesh* InMesh);
	void SetThroughCameras(bool bInThrough) { bThroughCameras = bInThrough; }
	TSharedRef<SWidget> MakeTimeline();

	bool IsThroughCameras() const { return bThroughCameras && Request->Cameras.Shots.Num() > 0; }
	const FEntrancePath& GetPath() const { return Path; }

	virtual bool IsReady() const override { return Anim.IsValid(); }
	virtual void OnTouched() override { bThroughCameras = false; }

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
	TStrongObjectPtr<UAnimSequence> Anim;
	TWeakObjectPtr<USkeletalMesh> Mesh;
	USkeletalMeshComponent* Wrestler = nullptr;
	FEntrancePath Path;
	bool bThroughCameras = true;
	int32 StripCount = -1;
};
