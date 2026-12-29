#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "EntranceMakerCore.h"

class FAssetThumbnailPool;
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
};
