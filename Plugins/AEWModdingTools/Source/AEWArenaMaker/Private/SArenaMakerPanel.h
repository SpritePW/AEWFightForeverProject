#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Input/SComboBox.h"
#include "AEWArenaTools.h"

class SCheckBox;
class FArenaLogCapture;
struct FAssetData;

struct FArenaTemplateItem
{
	FString Package;
	FString Name;
	FString Folder;
};

class SArenaMakerPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SArenaMakerPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual ~SArenaMakerPanel();

	void EditAsset(const FAssetData& Asset);

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	void Refresh(bool bQuiet = false);
	void QueueRefresh();
	void OnAssetChanged(const struct FAssetData& Asset);
	void OnAssetRenamed(const struct FAssetData& Asset, const FString& OldPath);
	void Create();
	void StartNew();
	void EditMap(const FString& Map);
	void SaveArena();
	void OpenMap();
	void DeleteArena();
	bool IsEditing() const { return !EditedMap.IsEmpty(); }
	TSharedRef<SWidget> MakePicture(FString* Target);
	void AddLog(const FString& Line);
	bool IdProblem() const;
	FString MapName() const;
	FText GetStatusText() const;
	FText GetPreviewText() const;

	TArray<TSharedPtr<FArenaTemplateItem>> AllTemplates;
	TSharedPtr<SComboBox<TSharedPtr<FArenaTemplateItem>>> TemplateBox;
	TSharedPtr<class SMadeList> List;
	TSharedPtr<FArenaTemplateItem> Selected;

	TArray<FAEWArenaListEntry> Arenas;
	int32 NextId = -1;

	FString EditedMap;
	FString Name = TEXT("MyArena");
	FString DisplayName;
	FString Thumbnail;
	FString Background;
	TSharedPtr<class FAssetThumbnailPool> PicturePool;
	FString ParentFolder;
	int32 ArenaId = 0;
	int32 ChunkId = 0;
	bool bCreateLabel = true;
	bool bRegister = true;

	bool bRefreshPending = false;
	double RefreshAt = 0.0;
	FDelegateHandle AddedHandle;
	FDelegateHandle RemovedHandle;
	FDelegateHandle RenamedHandle;

	mutable int32 CheckedId = -1;
	mutable bool bCheckedFree = true;

	FString LogText;
	TSharedPtr<FArenaLogCapture> LogCapture;
};
