#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "EntranceMakerCore.h"

class FAssetThumbnailPool;

class SEntranceMaker : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEntranceMaker) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	void ReloadTables();
	void SuggestIds(bool bEntrance = true, bool bUnlock = true);
	void BrowseFbx();
	void SetFbx(const FString& File);
	void CheckOnly();
	void DoMake();
	void AddLog(const FString& Line);
	void OnSettingsChanged(UObject* Settings, FPropertyChangedEvent& Event);
	FText GetStatusText() const;
	FText GetSidecarText() const;
	FText GetPlanText() const;

	TSharedRef<SWidget> MakeNumber(int32* Target);
	TSharedRef<SWidget> MakeFloat(float* Target);

	FEntranceMakerTables Tables;
	FEntranceRequest Request;
	FEntranceSidecar Sidecar;
	TSharedPtr<FAssetThumbnailPool> ThumbnailPool;
	FString LogText;
};
