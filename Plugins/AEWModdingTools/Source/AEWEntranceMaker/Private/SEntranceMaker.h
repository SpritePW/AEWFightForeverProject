#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "EntranceMakerCore.h"

class FAssetThumbnailPool;
class SEntrancePreview;
struct FAssetData;

class SEntranceMaker : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEntranceMaker) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void EditAsset(const FAssetData& Asset);

private:
	void ReloadTables();
	void SuggestIds(bool bEntrance = true, bool bUnlock = true);
	void BrowseFbx(int32 Wrestler);
	void SetFiles(int32 Wrestler, TArray<FString> Files);
	void SetFbx(int32 Wrestler, const FString& File);
	void SetKind(EEntranceKind Kind);
	void SetVictory(bool bVictory);
	TSharedRef<SWidget> MakePurposeButton(bool bVictory, const FText& Text);
	TSharedRef<SWidget> MakeTicks(bool* First, const FText& FirstText, bool* Second, const FText& SecondText);
	bool CanBeKind(EEntranceKind Kind) const;
	TSharedRef<SWidget> MakeKindButton(EEntranceKind Kind, const FText& Text);
	TSharedRef<SWidget> MakeFbxField(int32 Wrestler);
	TSharedRef<SWidget> MakeMember(int32 Wrestler, const FText& Label, const FText& OffsetLabel);
	void StartNew();
	void EditRow(FName Row);
	void RefreshList();
	void DoMake();
	void DeleteEntrance();
	void ShowAssets(FName Row, bool bReadCameras);
	void ShowModel();
	void CutHere();
	void Split(int32 Index, float Time);
	void GlideHere();
	void JoinAll(bool bJoin);
	bool IsOneCamera() const;
	bool CanHaveEnd() const;
	void RemoveShot();
	void GoTo(bool bEnd);
	void UseView(bool bEnd);
	void NewCameras();
	void OpenSequence();
	FEntranceShot* CurrentShot();
	TSharedRef<SWidget> MakeCameras();
	TSharedRef<SWidget> MakeShotNumber(TFunction<float*(FEntranceShot&)> Field, float Step, float Lowest, int32 Side);
	TSharedRef<SWidget> MakeShotLength();
	void ShowMoment(float Time);
	TSharedRef<SWidget> MakeShotVector(FEntranceView FEntranceShot::* View, FVector FEntranceView::* Field, int32 Side);
	TSharedRef<SWidget> MakeShotCheck(bool FEntranceShot::* Field);
	FText GetShotText() const;
	void AddLog(const FString& Line);
	void OnSettingsChanged(UObject* Settings, FPropertyChangedEvent& Event);
	FText GetStatusText() const;
	FText GetSidecarText() const;

	FEntranceMakerTables Tables;
	FEntranceRequest Request;
	FEntranceSidecar Sidecars[FEntranceRequest::MaxWrestlers];
	TSharedPtr<FAssetThumbnailPool> ThumbnailPool;
	FString LogText;
	TSharedPtr<class SMadeList> List;
	TSharedPtr<SEntrancePreview> Preview;
	int32 LengthOf = INDEX_NONE;
};
