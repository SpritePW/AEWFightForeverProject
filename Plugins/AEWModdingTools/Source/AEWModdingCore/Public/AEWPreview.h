#pragma once

#include "CoreMinimal.h"
#include "SEditorViewport.h"

class FCanvas;
class FPreviewScene;
class FSceneView;
class FViewport;
class UAnimSequence;
class USkeletalMesh;
class USkeletalMeshComponent;

class AEWMODDINGCORE_API SAEWPreview : public SEditorViewport
{
public:
	virtual ~SAEWPreview();

	static USkeletalMesh* FindModel(const FSoftObjectPath& Model, const FSoftObjectPath& Skeleton, FString& OutProblem);

	virtual bool IsReady() const = 0;

	void Advance(float DeltaSeconds);
	void SetTime(float InTime);
	void TogglePlay();
	void Pause() { bPlaying = false; }
	bool IsPlaying() const { return bPlaying; }
	float GetTime() const { return Time; }
	float GetSeconds() const { return Seconds; }
	FVector GetViewAt() const;
	FRotator GetViewLook() const;

	virtual void OnTouched() {}
	virtual void DrawLabels(FViewport& InViewport, FSceneView& View, FCanvas& Canvas) {}

protected:
	void Start(const FVector& At, const FRotator& Look);
	void AddBlock(const FVector& Center, const FVector& Size, const FRotator& Rotation, const FLinearColor& Color);
	void AddRing(const FVector& Offset);
	USkeletalMeshComponent* AddWrestler();
	static void Show(USkeletalMeshComponent* Wrestler, USkeletalMesh* Mesh, UAnimSequence* Anim);

	virtual void MakeScene() = 0;
	virtual void Update() {}
	virtual float GetSpeed() const { return 1.f; }
	virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override;
	virtual void PopulateViewportOverlays(TSharedRef<SOverlay> Overlay) override;
	virtual FText GetEmptyText() const = 0;

	float Time = 0.f;
	float Seconds = 0.f;
	bool bPlaying = false;
	bool bRepeat = false;

private:
	TSharedPtr<FPreviewScene> Scene;
	FVector StartAt = FVector::ZeroVector;
	FRotator StartLook = FRotator::ZeroRotator;
};
