#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Input/SComboBox.h"
#include "AEWOwnership.h"

class SModRowsPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SModRowsPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	static const FName TabName;

private:
	void Refresh();
	void ApplyFilter();
	void AssignSelected(const FString& Owner);
	void ClearSelected();
	void RemoveStale();
	FText SummaryText() const;
	FText StatusText() const;
	TSharedRef<ITableRow> OnGenerateRow(TSharedPtr<AEWOwnership::FRowOwner> Item, const TSharedRef<STableViewBase>& Owner);
	TSharedRef<SWidget> MakeModWidget(TSharedPtr<FString> Item) const;
	FText ModChoiceText(TSharedPtr<FString> Item) const;

	TArray<TSharedPtr<AEWOwnership::FRowOwner>> All;
	TArray<TSharedPtr<AEWOwnership::FRowOwner>> Shown;
	TArray<AEWOwnership::FModInfo> Mods;
	TArray<TSharedPtr<FString>> FilterOptions;
	TArray<TSharedPtr<FString>> OwnerOptions;
	TSharedPtr<FString> Filter;
	TSharedPtr<FString> Target;
	FString Search;
	FString LogText;
	TSharedPtr<SListView<TSharedPtr<AEWOwnership::FRowOwner>>> List;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> FilterCombo;
	TSharedPtr<SComboBox<TSharedPtr<FString>>> TargetCombo;
};
