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
	void BrowseFbx();
	void SetFbx(const FString& File);
	void StartNew();
	void EditRow(FName Row);
	void RefreshList();
	void DoMake();
	void DeleteEntrance();
	void ShowAssets(FName Row, bool bReadCameras);
	void ShowModel();
	void CutHere();
	void RemoveShot();
	void GoTo(bool bEnd);
	void UseView(bool bEnd);
	void NewCameras();
	void OpenSequence();
	FEntranceShot* CurrentShot();
	TSharedRef<SWidget> MakeCameras();
	TSharedRef<SWidget> MakeShotNumber(TFunction<float*(FEntranceShot&)> Field, float Lowest, float Highest, int32 Side);
	TSharedRef<SWidget> MakeShotVector(FEntranceView FEntranceShot::* View, FVector FEntranceView::* Field, int32 Side);
	TSharedRef<SWidget> MakeShotCheck(bool FEntranceShot::* Field);
	FText GetShotText() const;
	void AddLog(const FString& Line);
	void OnSettingsChanged(UObject* Settings, FPropertyChangedEvent& Event);
	FText GetStatusText() const;
	FText GetSidecarText() const;

	FEntranceMakerTables Tables;
	FEntranceRequest Request;
	FEntranceSidecar Sidecar;
	TSharedPtr<FAssetThumbnailPool> ThumbnailPool;
	FString LogText;
	TSharedPtr<class SMadeList> List;
	TSharedPtr<SEntrancePreview> Preview;
};
