#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "EditPartMakerCore.h"

class STextComboBox;
class FAssetThumbnailPool;
class SMadeList;
struct FAssetData;

class SEditPartMaker : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SEditPartMaker) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetMesh(USkeletalMesh* Mesh);

	void EditAsset(const FAssetData& Asset);

private:
	bool IsEditing() const { return !EditingRow.IsEmpty(); }
	void StartNew();
	void EditRow(const FString& Row);
	bool ConfirmDiscard();
	void OnPartPicked(const FString& Row);
	void ReloadTables();
	void SuggestIds(bool bPartsID = true, bool bUnlockID = true);
	void DoMake();
	void ImportOldMods();
	void ImportNewModel();
	void DeleteSelected();
	void MatchSelected();
	void ShowRequest();
	void AddLog(const FString& Line);
	void OnSettingsChanged(UObject* Settings, FPropertyChangedEvent& Event);
	void RefreshPartList();
	FText GetStatusText() const;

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

	TSharedPtr<SMadeList> List;
};
