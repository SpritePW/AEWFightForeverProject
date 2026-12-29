#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class ITableRow;
class STableViewBase;
template <typename ItemType> class SListView;

struct FMadeItem
{
	FString Key;
	TArray<FString> Cells;
};

class AEWMODDINGCORE_API SMadeList : public SCompoundWidget
{
public:
	using FItemPtr = TSharedPtr<FMadeItem>;

	SLATE_BEGIN_ARGS(SMadeList) : _MultiSelect(false) {}
		SLATE_ARGUMENT(TArray<FText>, Columns)
		SLATE_ARGUMENT(bool, MultiSelect)
		SLATE_ARGUMENT(TFunction<void(const FString&)>, OnPicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetItems(const TArray<FMadeItem>& Items);
	bool Select(const FString& Key);
	TArray<FString> GetSelected() const;
	int32 Num() const { return All.Num(); }

private:
	void ApplyFilter();
	TSharedRef<ITableRow> MakeRow(FItemPtr Item, const TSharedRef<STableViewBase>& Owner);

	TFunction<void(const FString&)> OnPicked;
	TArray<FItemPtr> All;
	TArray<FItemPtr> Shown;
	TSharedPtr<SListView<FItemPtr>> View;
	FString Filter;
};
