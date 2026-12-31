#pragma once

#include "CoreMinimal.h"
#include "AEWPreview.h"
#include "AnimImporterCore.h"
#include "UObject/StrongObjectPtr.h"

class SMovePreview : public SAEWPreview
{
public:
	SLATE_BEGIN_ARGS(SMovePreview) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, FAnimImportRequest* InRequest);

	void SetMove(const FAnimEdit* Edit, USkeletalMesh* InModel, USkeletalMesh* InOpponent);
	TSharedRef<SWidget> MakeTimeline(TFunction<void()> OnSoundHere);

	int32 GetFirstRole() const;
	int32 GetFrame() const;
	int32 GetHitFrame() const;
	float PlaceOf(int32 Frame) const;
	void Scrub(float Place);
	TArray<int32> SoundFrames() const;

	virtual bool IsReady() const override { return Seconds > 0.f; }
	virtual void DrawLabels(FViewport& InViewport, FSceneView& View, FCanvas& Canvas) override;

protected:
	virtual void MakeScene() override;
	virtual void Update() override;
	virtual float GetSpeed() const override;
	virtual void PopulateViewportOverlays(TSharedRef<SOverlay> Overlay) override;
	virtual FText GetEmptyText() const override;

private:
	enum { Parts = 3, Groups = 3 };

	bool HasGroup(int32 Index) const;
	void SetGroup(int32 Index);
	void Step(int32 Frames);
	void HitHere();
	int32 RoleIn(int32 Index, int32 Part) const;
	UAnimSequence* AnimOf(int32 Role) const;
	FText GetFrameText() const;

	FAnimImportRequest* Request = nullptr;
	TStrongObjectPtr<UAnimSequence> Anims[EMoveRole::Count];
	TWeakObjectPtr<USkeletalMesh> Model;
	TWeakObjectPtr<USkeletalMesh> Opponent;
	USkeletalMeshComponent* Wrestlers[Parts] = {};
	int32 Group = 0;
};
