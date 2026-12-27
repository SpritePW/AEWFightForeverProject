#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "EditPartMakerCore.h"

class STextComboBox;
class FAssetThumbnailPool;
class ITableRow;
class STableViewBase;
template <typename ItemType> class SListView;
struct FAssetData;

struct FEditPartListItem
{
	FString Row;
	FString PartsID;
	FString Slot;
	FString Label;
	bool bMissing = false;
};

class SEditPartMaker : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEditPartMaker) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetMesh(USkeletalMesh* Mesh);

private:
	bool IsEditing() const { return !EditingRow.IsEmpty(); }
	void StartNew();
	void EditRow(const FString& Row);
	void SelectEditedRow();
	bool ConfirmDiscard();
	void OnPartSelected(TSharedPtr<FEditPartListItem> Item, ESelectInfo::Type How);
	void ReloadTables();
	void SuggestIds(bool bPartsID = true, bool bUnlockID = true);
	void CheckOnly();
	void DoMake();
	void UseContentBrowserSelection();
	void ImportOldMods();
	void ImportNewModel();
	void DeleteSelected();
	void ShowRequest();
	void AddLog(const FString& Line);
	void OpenSettings();
	void OnSettingsChanged(UObject* Settings, FPropertyChangedEvent& Event);
	void RefreshPartList();
	void ApplyFilter();
	FText GetStatusText() const;
	TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<FEditPartListItem> Item, const TSharedRef<STableViewBase>& Owner);

	TSharedRef<SWidget> MakeRow(const FText& Label, TSharedRef<SWidget> Content, const FText& Tooltip = FText::GetEmpty());
	TSharedRef<SWidget> MakeTextField(FString* Target, const FText& Hint);
	TSharedRef<STextComboBox> MakeCombo(TArray<TSharedPtr<FString>>* Options, FString* Target);
	static void FillOptions(TArray<TSharedPtr<FString>>& Out, const TArray<FString>& Values, const TArray<FString>& Leading = TArray<FString>());
	static void Select(const TSharedPtr<STextComboBox>& Combo, const TArray<TSharedPtr<FString>>& Options, const FString& Value, FString* Target);
	static void AddOption(const TSharedPtr<STextComboBox>& Combo, TArray<TSharedPtr<FString>>& Options, const FString& Value);

	FEditPartMakerTables Tables;
	FPartRequest Request;
	FPartRequest Saved;
	FString EditingRow;

	TArray<TSharedPtr<FString>> SlotOptions;
	TArray<TSharedPtr<FString>> GenderOptions;
	TArray<TSharedPtr<FString>> FaceOptions;
	TArray<TSharedPtr<FString>> AttireOptions;
	TArray<TSharedPtr<FString>> WACategoryOptions;
	TArray<TSharedPtr<FString>> CompatibleOptions;

	TSharedPtr<STextComboBox> SlotCombo;
	TSharedPtr<STextComboBox> GenderCombo;
	TSharedPtr<STextComboBox> FaceCombo;
	TSharedPtr<STextComboBox> AttireCombo;
	TSharedPtr<STextComboBox> WACategoryCombo;
	TSharedPtr<STextComboBox> CompatibleCombo;

	TSharedPtr<FAssetThumbnailPool> ThumbnailPool;
	FString LogText;

	TArray<TSharedPtr<FEditPartListItem>> AllParts;
	TArray<TSharedPtr<FEditPartListItem>> VisibleParts;
	TSharedPtr<SListView<TSharedPtr<FEditPartListItem>>> ListView;
	FString FilterText;
};
