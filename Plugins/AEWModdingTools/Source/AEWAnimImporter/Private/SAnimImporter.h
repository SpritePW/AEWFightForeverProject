#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"
#include "AnimImporterCore.h"

class FAssetThumbnailPool;
class SMovePreview;
class SComboButton;
struct FAssetData;
template <typename OptionType> class SComboBox;
struct FMoveTemplate;
struct FMoveType;

class SAnimImporter : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAnimImporter) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void EditAsset(const FAssetData& Asset);

private:
	using FTemplatePtr = TSharedPtr<FMoveTemplate>;
	using FTypePtr = TSharedPtr<FMoveType>;

	bool IsEditing() const { return Edit.IsValid(); }
	void StartNew();
	void SaveEdit();
	void MakeNew();
	void DeleteEdited();
	void RefreshList();
	void ShowPreview();
	void SoundHere();
	void OnSettingsChanged(UObject* Settings, struct FPropertyChangedEvent& Event);
	void SuggestIds(bool bMove = true, bool bUnlock = true);
	TArray<FString> AskForFiles(bool bSeveral) const;
	void AddFiles();
	void PickPart(int32 Role);
	bool HasParts() const;
	bool IsPartShown(int32 Role) const;
	bool IsPartNeeded(int32 Role) const;
	bool IsPair() const;
	TArray<int32> MissingParts() const;
	TSharedRef<SWidget> MakePart(int32 Role, const FText& Label);
	bool Import();
	void ShowResult(const TArray<UObject*>& Assets);
	void AddLog(const FString& Line);
	void AddLogs(const TArray<FString>& Lines);

	TSharedRef<SWidget> MakeFrame(int32* Target, int32 Unset);
	TSharedRef<SWidget> MakeSound(FAnimEventPick* Event);
	void RebuildSounds();
	TSharedRef<SWidget> MakeSoundRow(int32 Row);
	TSharedRef<SWidget> MakeSoundMenu(int32 Row);
	TSharedRef<SWidget> MakeRoleMenu(int32 Row);
	void ReadSounds();
	void SearchSounds(const FString& Words);
	TSharedRef<SWidget> MakeTypePicker();
	TSharedRef<SWidget> MakeEndingPicker();
	void PickTypical();
	TSharedRef<SWidget> MakeTemplatePicker();
	TSharedRef<SWidget> MakeTemplateList();
	void SearchTemplates(const FString& Words);

	FText GetStatusText() const;
	FText GetMissingText() const;
	FText GetFilesText() const;

	FAnimEdit Edit;
	TArray<FString> Files;
	TSharedPtr<class SMadeList> List;
	TSharedPtr<SMovePreview> Preview;
	FAnimImportRequest Request;
	TSharedPtr<FAssetThumbnailPool> ThumbnailPool;
	FString LogText;
	TArray<FTypePtr> TypeOptions;
	TSharedPtr<SComboBox<FTypePtr>> TypeBox;
	TArray<TSharedPtr<int32>> EndingOptions;
	int32 WantedType = 0;
	int32 WantedEnding = 0;
	TArray<FTemplatePtr> ShownTemplates;
	TSharedPtr<SListView<FTemplatePtr>> TemplateView;
	TSharedPtr<SComboButton> TemplateButton;
	TSharedPtr<class SVerticalBox> SoundBox;
	TArray<TSharedPtr<FString>> AllSounds;
	TArray<TSharedPtr<FString>> ShownSounds;
	TSharedPtr<SListView<TSharedPtr<FString>>> SoundView;
};
