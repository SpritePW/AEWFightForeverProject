#include "SModRowsPanel.h"
#include "AEWModdingSettings.h"
#include "AEWPackaging.h"
#include "AEWToolUI.h"
#include "Framework/Docking/TabManager.h"
#include "Misc/PackageName.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/SHeaderRow.h"

#define LOCTEXT_NAMESPACE "AEWModRows"

const FName SModRowsPanel::TabName(TEXT("AEWModRows"));

using namespace AEWOwnership;

namespace ModRowColumns
{
	static const FName Table(TEXT("Table"));
	static const FName Row(TEXT("Row"));
	static const FName Mod(TEXT("Mod"));
	static const FName How(TEXT("How"));
	static const FName Detail(TEXT("Detail"));
}

namespace
{
	const FString FilterAll(TEXT("#all"));
	const FString FilterNone(TEXT("#none"));

	FText OwnerLabel(const FString& Value)
	{
		if (Value == FilterAll)
		{
			return LOCTEXT("FilterAll", "All rows");
		}
		if (Value == FilterNone)
		{
			return LOCTEXT("FilterNone", "Unassigned");
		}
		return FText::FromString(ModName(Value));
	}

	FSlateColor HowColor(EHow How)
	{
		switch (How)
		{
		case EHow::Set: return FSlateColor(FLinearColor(0.45f, 0.85f, 0.45f));
		case EHow::Shared: return FSlateColor(FLinearColor(0.55f, 0.7f, 1.f));
		case EHow::Assets: return FSlateColor(FLinearColor(0.9f, 0.85f, 0.5f));
		case EHow::Linked: return FSlateColor(FLinearColor(0.85f, 0.7f, 0.5f));
		default: return FSlateColor(FLinearColor(0.95f, 0.45f, 0.4f));
		}
	}
}

class SModRowItem : public SMultiColumnTableRow<TSharedPtr<FRowOwner>>
{
public:
	SLATE_BEGIN_ARGS(SModRowItem) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, const TSharedRef<STableViewBase>& Owner, TSharedPtr<FRowOwner> InItem)
	{
		Item = InItem;
		SMultiColumnTableRow<TSharedPtr<FRowOwner>>::Construct(FSuperRowType::FArguments(), Owner);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& Column) override
	{
		FText Text;
		FText Tip;
		FSlateColor Color = FSlateColor::UseForeground();
		if (Column == ModRowColumns::Table)
		{
			Text = FText::FromString(Item->TableName);
			Tip = FText::FromString(Item->Table);
		}
		else if (Column == ModRowColumns::Row)
		{
			Text = FText::FromName(Item->Row);
		}
		else if (Column == ModRowColumns::Mod)
		{
			Text = Item->Owner.IsEmpty() ? FText::GetEmpty() : FText::FromString(ModName(Item->Owner));
			Tip = FText::FromString(Item->Owner);
		}
		else if (Column == ModRowColumns::How)
		{
			Text = HowText(Item->How);
			Color = HowColor(Item->How);
		}
		else
		{
			Text = FText::FromString(Item->Detail);
			Tip = Text;
		}
		return SNew(SBox).Padding(FMargin(4.f, 1.f))
			[
				SNew(STextBlock).Text(Text).ToolTipText(Tip).ColorAndOpacity(Color)
			];
	}

private:
	TSharedPtr<FRowOwner> Item;
};

void SModRowsPanel::Construct(const FArguments&)
{
	SAssignNew(List, SListView<TSharedPtr<FRowOwner>>)
		.ListItemsSource(&Shown)
		.SelectionMode(ESelectionMode::Multi)
		.OnGenerateRow(this, &SModRowsPanel::OnGenerateRow)
		.HeaderRow
		(
			SNew(SHeaderRow)
			+ SHeaderRow::Column(ModRowColumns::Table).DefaultLabel(LOCTEXT("ColTable", "Table")).FillWidth(0.3f)
			+ SHeaderRow::Column(ModRowColumns::Row).DefaultLabel(LOCTEXT("ColRow", "Row")).FillWidth(0.18f)
			+ SHeaderRow::Column(ModRowColumns::Mod).DefaultLabel(LOCTEXT("ColMod", "Mod")).FillWidth(0.2f)
			+ SHeaderRow::Column(ModRowColumns::How).DefaultLabel(LOCTEXT("ColHow", "How")).FixedWidth(60.f)
			+ SHeaderRow::Column(ModRowColumns::Detail).DefaultLabel(LOCTEXT("ColDetail", "Why")).FillWidth(0.32f)
		);

	TSharedRef<SWidget> Left = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 4.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[
				SNew(SSearchBox)
				.HintText(LOCTEXT("SearchHint", "Search table, row or mod"))
				.OnTextChanged_Lambda([this](const FText& T) { Search = T.ToString(); ApplyFilter(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(6.f, 0.f, 0.f, 0.f)
			[
				SNew(SBox).MinDesiredWidth(180.f)
				[
					SAssignNew(FilterCombo, SComboBox<TSharedPtr<FString>>)
					.OptionsSource(&FilterOptions)
					.OnGenerateWidget(this, &SModRowsPanel::MakeModWidget)
					.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type) { if (V.IsValid()) { Filter = V; ApplyFilter(); } })
					[
						SNew(STextBlock).Text_Lambda([this]() { return ModChoiceText(Filter); })
					]
				]
			]
		]
		+ SVerticalBox::Slot().FillHeight(1.f)
		[
			List.ToSharedRef()
		];

	TSharedRef<SWidget> Assign = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
		[
			AEWToolUI::MakeRow(LOCTEXT("ModRow", "Mod"),
				SAssignNew(TargetCombo, SComboBox<TSharedPtr<FString>>)
				.OptionsSource(&OwnerOptions)
				.OnGenerateWidget(this, &SModRowsPanel::MakeModWidget)
				.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type) { if (V.IsValid()) { Target = V; } })
				[
					SNew(STextBlock).Text_Lambda([this]() { return Target.IsValid() ? ModChoiceText(Target) : LOCTEXT("PickMod", "Pick a mod"); })
				],
				LOCTEXT("ModRowTip", "The mod (label) the selected rows belong to."), 60.f)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
			[
				AEWToolUI::MakePrimaryButton(LOCTEXT("Assign", "Assign"), LOCTEXT("AssignTip", "Give the selected rows to this mod."),
					[this]() { if (Target.IsValid()) { AssignSelected(*Target); } },
					TAttribute<bool>::Create([this]() { return Target.IsValid() && List->GetNumItemsSelected() > 0; }))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
			[
				AEWToolUI::MakeButton(LOCTEXT("Shared", "Shared"), LOCTEXT("SharedTip", "Mark the selected rows as used by every mod."),
					[this]() { AssignSelected(SharedOwner()); },
					TAttribute<bool>::Create([this]() { return List->GetNumItemsSelected() > 0; }))
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				AEWToolUI::MakeButton(LOCTEXT("Auto", "Auto"), LOCTEXT("AutoTip", "Forget the set owner and work it out from the row's assets."),
					[this]() { ClearSelected(); },
					TAttribute<bool>::Create([this]() { return List->GetNumItemsSelected() > 0; }))
			]
		];

	TSharedRef<SWidget> Right = AEWToolUI::MakeSidePanel(SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			AEWToolUI::MakeSection(LOCTEXT("AssignSection", "Assign selected rows"), Assign)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			AEWToolUI::MakeSection(LOCTEXT("ModsSection", "Rows per mod"),
				SNew(STextBlock).AutoWrapText(true).Text_Lambda([this]() { return SummaryText(); }))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			AEWToolUI::MakeSection(LOCTEXT("HowSection", "How"),
				SNew(STextBlock).AutoWrapText(true).Text(LOCTEXT("HowHelp",
					"set: assigned here or by a tool\nshared: packed with every mod\nassets: the row points at assets inside the mod's label\nlinked: unlock row of a row the mod owns\n-: nobody yet")))
		]);

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			AEWToolUI::MakeToolbar(
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
				[
					AEWToolUI::MakeButton(LOCTEXT("Refresh", "Refresh"), LOCTEXT("RefreshTip", "Read the tables and labels again."), [this]() { Refresh(); })
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					AEWToolUI::MakeButton(LOCTEXT("Prune", "Remove Stale"), LOCTEXT("PruneTip", "Drop set owners whose row, table or label is gone."), [this]() { RemoveStale(); })
				],
				TAttribute<FText>::Create([this]() { return StatusText(); }))
		]
		+ SVerticalBox::Slot().FillHeight(1.f)
		[
			AEWToolUI::MakeBody(Left, Right, &LogText, 0.68f)
		]
	];

	Refresh();
}

TSharedRef<SWidget> SModRowsPanel::MakeModWidget(TSharedPtr<FString> Item) const
{
	return SNew(STextBlock).Text(ModChoiceText(Item)).ToolTipText(FText::FromString(Item.IsValid() ? *Item : FString()));
}

FText SModRowsPanel::ModChoiceText(TSharedPtr<FString> Item) const
{
	return Item.IsValid() ? OwnerLabel(*Item) : FText::GetEmpty();
}

void SModRowsPanel::Refresh()
{
	const FString OldFilter = Filter.IsValid() ? *Filter : FilterAll;
	const FString OldTarget = Target.IsValid() ? *Target : FString();
	Reload();
	TArray<FRowOwner> Rows;
	Collect(Rows, &Mods);
	All.Reset();
	for (FRowOwner& R : Rows)
	{
		All.Add(MakeShared<FRowOwner>(MoveTemp(R)));
	}

	FilterOptions.Reset();
	OwnerOptions.Reset();
	FilterOptions.Add(MakeShared<FString>(FilterAll));
	FilterOptions.Add(MakeShared<FString>(FilterNone));
	FilterOptions.Add(MakeShared<FString>(SharedOwner()));
	OwnerOptions.Add(MakeShared<FString>(SharedOwner()));
	const FString Essentials = NormalizeLabel(AEWPackaging::Settings()->DataTablesLabel);
	FilterOptions.Add(MakeShared<FString>(Essentials));
	OwnerOptions.Add(MakeShared<FString>(Essentials));
	for (const FModInfo& M : Mods)
	{
		FilterOptions.Add(MakeShared<FString>(M.Label));
		OwnerOptions.Add(MakeShared<FString>(M.Label));
	}
	Filter = FilterOptions[0];
	for (const TSharedPtr<FString>& O : FilterOptions)
	{
		if (*O == OldFilter)
		{
			Filter = O;
		}
	}
	Target.Reset();
	for (const TSharedPtr<FString>& O : OwnerOptions)
	{
		if (*O == OldTarget)
		{
			Target = O;
		}
	}
	if (FilterCombo.IsValid())
	{
		FilterCombo->RefreshOptions();
	}
	if (TargetCombo.IsValid())
	{
		TargetCombo->RefreshOptions();
	}
	ApplyFilter();
}

void SModRowsPanel::ApplyFilter()
{
	Shown.Reset();
	const FString F = Filter.IsValid() ? *Filter : FilterAll;
	for (const TSharedPtr<FRowOwner>& R : All)
	{
		if (F == FilterNone && R->How != EHow::None)
		{
			continue;
		}
		if (F == SharedOwner() && R->How != EHow::Shared)
		{
			continue;
		}
		if (F != FilterAll && F != FilterNone && F != SharedOwner() && R->Owner != F)
		{
			continue;
		}
		if (!Search.IsEmpty() && !R->TableName.Contains(Search) && !R->Row.ToString().Contains(Search) && !ModName(R->Owner).Contains(Search) && !R->Detail.Contains(Search))
		{
			continue;
		}
		Shown.Add(R);
	}
	if (List.IsValid())
	{
		List->RequestListRefresh();
	}
}

void SModRowsPanel::AssignSelected(const FString& Owner)
{
	const TArray<TSharedPtr<FRowOwner>> Selected = List->GetSelectedItems();
	for (const TSharedPtr<FRowOwner>& R : Selected)
	{
		SetOwner(R->Table, R->Row, Owner, false);
	}
	Save();
	LogText = FString::Printf(TEXT("%d row(s) given to %s.\n"), Selected.Num(), *ModName(Owner)) + LogText;
	Refresh();
}

void SModRowsPanel::ClearSelected()
{
	const TArray<TSharedPtr<FRowOwner>> Selected = List->GetSelectedItems();
	for (const TSharedPtr<FRowOwner>& R : Selected)
	{
		ClearOwner(R->Table, R->Row, false);
	}
	Save();
	LogText = FString::Printf(TEXT("%d row(s) set back to automatic.\n"), Selected.Num()) + LogText;
	Refresh();
}

void SModRowsPanel::RemoveStale()
{
	TArray<FString> Log;
	const int32 Removed = Prune(&Log);
	FString Text = FString::Printf(TEXT("Removed %d stale owner(s).\n"), Removed);
	for (const FString& L : Log)
	{
		Text += TEXT("  ") + L + TEXT("\n");
	}
	LogText = Text + LogText;
	Refresh();
}

FText SModRowsPanel::StatusText() const
{
	int32 None = 0;
	for (const TSharedPtr<FRowOwner>& R : All)
	{
		None += R->How == EHow::None ? 1 : 0;
	}
	return FText::Format(LOCTEXT("Status", "{0} rows in _New tables, {1} unassigned, {2} mods"), All.Num(), None, Mods.Num());
}

FText SModRowsPanel::SummaryText() const
{
	TMap<FString, int32> Counts;
	int32 Shared = 0;
	int32 None = 0;
	for (const TSharedPtr<FRowOwner>& R : All)
	{
		if (R->How == EHow::None)
		{
			++None;
		}
		else if (R->How == EHow::Shared)
		{
			++Shared;
		}
		else
		{
			Counts.FindOrAdd(R->Owner) += 1;
		}
	}
	const FString Essentials = NormalizeLabel(AEWPackaging::Settings()->DataTablesLabel);
	FString Text = FString::Printf(TEXT("%s: %d\n"), *ModName(Essentials), Counts.FindRef(Essentials));
	Counts.Remove(Essentials);
	for (const FModInfo& M : Mods)
	{
		Text += FString::Printf(TEXT("%s (chunk %d): %d\n"), *M.Name, M.Chunk, Counts.FindRef(M.Label));
		Counts.Remove(M.Label);
	}
	for (const TPair<FString, int32>& C : Counts)
	{
		Text += FString::Printf(TEXT("%s (missing label): %d\n"), *ModName(C.Key), C.Value);
	}
	Text += FString::Printf(TEXT("Shared: %d\nUnassigned: %d"), Shared, None);
	return FText::FromString(Text);
}

TSharedRef<ITableRow> SModRowsPanel::OnGenerateRow(TSharedPtr<FRowOwner> Item, const TSharedRef<STableViewBase>& Owner)
{
	return SNew(SModRowItem, Owner, Item);
}

namespace AEWOwnership
{
	void OpenPanel()
	{
		FGlobalTabmanager::Get()->TryInvokeTab(SModRowsPanel::TabName);
	}
}

#undef LOCTEXT_NAMESPACE
