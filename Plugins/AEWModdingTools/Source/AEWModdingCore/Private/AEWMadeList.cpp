#include "AEWMadeList.h"

#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

class SMadeListRow : public SMultiColumnTableRow<TSharedPtr<FMadeItem>>
{
public:
	SLATE_BEGIN_ARGS(SMadeListRow) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& Owner, TSharedPtr<FMadeItem> InItem)
	{
		Item = InItem;
		SMultiColumnTableRow<TSharedPtr<FMadeItem>>::Construct(FSuperRowType::FArguments(), Owner);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& Column) override
	{
		const int32 Index = FCString::Atoi(*Column.ToString());
		const FText Text = Item->Cells.IsValidIndex(Index) ? FText::FromString(Item->Cells[Index]) : FText::GetEmpty();
		return SNew(SBox).Padding(FMargin(4.f, 1.f))[ SNew(STextBlock).Text(Text).ToolTipText(Text) ];
	}

private:
	TSharedPtr<FMadeItem> Item;
};

void SMadeList::Construct(const FArguments& InArgs)
{
	OnPicked = InArgs._OnPicked;
	TSharedRef<SHeaderRow> Header = SNew(SHeaderRow);
	for (int32 i = 0; i < InArgs._Columns.Num(); ++i)
	{
		Header->AddColumn(SHeaderRow::Column(FName(*FString::FromInt(i))).DefaultLabel(InArgs._Columns[i]).FillWidth(i == 0 ? 0.4f : 1.f));
	}
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
		[
			SNew(SSearchBox).OnTextChanged_Lambda([this](const FText& Text) { Filter = Text.ToString(); ApplyFilter(); })
		]
		+ SVerticalBox::Slot().FillHeight(1.f)
		[
			SAssignNew(View, SListView<FItemPtr>)
			.ListItemsSource(&Shown)
			.SelectionMode(InArgs._MultiSelect ? ESelectionMode::Multi : ESelectionMode::Single)
			.OnGenerateRow(this, &SMadeList::MakeRow)
			.OnSelectionChanged_Lambda([this](FItemPtr Item, ESelectInfo::Type How)
			{
				if (How == ESelectInfo::Direct || !Item.IsValid())
				{
					return;
				}
				RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateLambda([this](double, float)
				{
					const TArray<FString> Selected = GetSelected();
					if (Selected.Num() == 1 && OnPicked)
					{
						OnPicked(Selected[0]);
					}
					return EActiveTimerReturnType::Stop;
				}));
			})
			.HeaderRow(Header)
		]
	];
}

void SMadeList::SetItems(const TArray<FMadeItem>& Items)
{
	const TArray<FString> Selected = GetSelected();
	All.Reset();
	for (const FMadeItem& Item : Items)
	{
		All.Add(MakeShared<FMadeItem>(Item));
	}
	All.StableSort([](const FItemPtr& A, const FItemPtr& B)
	{
		return A->Cells.Num() > 0 && B->Cells.Num() > 0 && FCString::Atoi(*A->Cells[0]) < FCString::Atoi(*B->Cells[0]);
	});
	View->ClearSelection();
	ApplyFilter();
	for (const FItemPtr& Item : Shown)
	{
		if (Selected.Contains(Item->Key))
		{
			View->SetItemSelection(Item, true, ESelectInfo::Direct);
		}
	}
}

bool SMadeList::Select(const FString& Key)
{
	const FItemPtr* Found = Key.IsEmpty() ? nullptr : Shown.FindByPredicate([&Key](const FItemPtr& Item) { return Item->Key == Key; });
	if (Found)
	{
		View->SetSelection(*Found, ESelectInfo::Direct);
		View->RequestScrollIntoView(*Found);
	}
	else
	{
		View->ClearSelection();
	}
	return Found != nullptr;
}

TArray<FString> SMadeList::GetSelected() const
{
	TArray<FString> Keys;
	for (const FItemPtr& Item : View->GetSelectedItems())
	{
		Keys.Add(Item->Key);
	}
	return Keys;
}

void SMadeList::ApplyFilter()
{
	TArray<FString> Words;
	Filter.ParseIntoArrayWS(Words);
	Shown.Reset();
	for (const FItemPtr& Item : All)
	{
		const FString Text = FString::Join(Item->Cells, TEXT(" "));
		if (!Words.ContainsByPredicate([&Text](const FString& Word) { return !Text.Contains(Word); }))
		{
			Shown.Add(Item);
		}
	}
	View->RequestListRefresh();
}

TSharedRef<ITableRow> SMadeList::MakeRow(FItemPtr Item, const TSharedRef<STableViewBase>& Owner)
{
	return SNew(SMadeListRow, Owner, Item);
}
