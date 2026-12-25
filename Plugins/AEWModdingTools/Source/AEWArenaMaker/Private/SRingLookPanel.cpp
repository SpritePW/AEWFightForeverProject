#include "SRingLookPanel.h"
#include "AEWArenaTools.h"
#include "AEWToolUI.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "Editor.h"
#include "EditorStyleSet.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "GameFramework/Actor.h"
#include "IDetailCustomization.h"
#include "IDetailPropertyRow.h"
#include "IDetailsView.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorDelegates.h"
#include "PropertyEditorModule.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AEWRingLook"

namespace
{
	struct FRingLookGroup
	{
		const TCHAR* Name;
		const TCHAR* Title;
		bool bBasic;
	};

	const FRingLookGroup RingLookGroups[] = {
		{ TEXT("Mat"), TEXT("Mat"), true },
		{ TEXT("Aprons"), TEXT("Aprons"), true },
		{ TEXT("Turnbuckle Pads"), TEXT("Turnbuckle pads"), true },
		{ TEXT("Posts"), TEXT("Corner posts"), true },
		{ TEXT("Ropes"), TEXT("Ropes"), true },
		{ TEXT("Create an Arena"), TEXT("Colours and logos"), true },
		{ TEXT("Ring Parts"), TEXT("Models for the whole ring"), true },
		{ TEXT("Apron Sides"), TEXT("One apron side only"), true },
		{ TEXT("Corner 1"), TEXT("Corner 1 only"), true },
		{ TEXT("Corner 2"), TEXT("Corner 2 only"), true },
		{ TEXT("Corner 3"), TEXT("Corner 3 only"), true },
		{ TEXT("Corner 4"), TEXT("Corner 4 only"), true },
		{ TEXT("Corner 5"), TEXT("Corner 5 only"), true },
		{ TEXT("Corner 6"), TEXT("Corner 6 only"), true },
		{ TEXT("Corner 7"), TEXT("Corner 7 only"), true },
		{ TEXT("Corner 8"), TEXT("Corner 8 only"), true },
		{ TEXT("MMA Octagon"), TEXT("MMA cage"), true },
		{ TEXT("In Game Shape"), TEXT("Size and position in the game"), false },
		{ TEXT("Preset"), TEXT("Which arena and ring this is for"), false },
	};

	FString RingLookGroupOf(const FProperty& Property)
	{
		const FString Category = Property.GetMetaData(TEXT("Category"));
		int32 Bar = INDEX_NONE;
		return Category.FindLastChar(TEXT('|'), Bar) ? Category.Mid(Bar + 1) : Category;
	}

	int32 RingLookNumberIn(const FString& Text, const TCHAR* Start)
	{
		return Text.StartsWith(Start) ? FCString::Atoi(*Text.Mid(FCString::Strlen(Start))) : 0;
	}

	bool RingLookShows(const FProperty& Property, const FRingLookFilter& Filter)
	{
		const FString Name = Property.GetName();
		const FString GroupName = RingLookGroupOf(Property);
		const FRingLookGroup* Group = nullptr;
		for (const FRingLookGroup& Entry : RingLookGroups)
		{
			Group = GroupName == Entry.Name ? &Entry : Group;
		}
		if (!Group || RingLookNumberIn(GroupName, TEXT("Corner ")) > Filter.Sides || RingLookNumberIn(Name, TEXT("ApronSide")) > Filter.Sides)
		{
			return false;
		}
		if (Filter.bEverything)
		{
			return true;
		}
		for (const TCHAR* Ending : { TEXT("Original"), TEXT("Result"), TEXT("TextureParameter"), TEXT("MaterialSlot"), TEXT("EditMaterial") })
		{
			if (Name.EndsWith(Ending))
			{
				return false;
			}
		}
		return Group->bBasic;
	}

	struct FRingLookLabel
	{
		const TCHAR* Name;
		const TCHAR* Label;
		const TCHAR* Tip;
	};

	const FRingLookLabel RingLookLabels[] = {
		{ TEXT("ApronClass"), TEXT("Apron model"), TEXT("The apron used on every side. None = leave the ring as it is.") },
		{ TEXT("RingMatClass"), TEXT("Mat model"), TEXT("The ring mat. None = leave the ring as it is.") },
		{ TEXT("TurnbuckleRow1Class"), TEXT("Top pad model"), TEXT("The top pad in every corner. None = leave the ring as it is.") },
		{ TEXT("TurnbuckleRow2Class"), TEXT("Middle pad model"), TEXT("The middle pad in every corner. None = leave the ring as it is.") },
		{ TEXT("TurnbuckleRow3Class"), TEXT("Bottom pad model"), TEXT("The bottom pad in every corner. None = leave the ring as it is.") },
		{ TEXT("CornerPostClass"), TEXT("Corner post model"), TEXT("The post in every corner. None = leave the ring as it is.") },
		{ TEXT("CornerJointClass"), TEXT("Corner joint model"), TEXT("The metal parts between the ropes and the posts. None = leave the ring as it is.") },
		{ TEXT("Rope1Color"), TEXT("Top rope colour"), nullptr },
		{ TEXT("Rope2Color"), TEXT("Middle rope colour"), nullptr },
		{ TEXT("Rope3Color"), TEXT("Bottom rope colour"), nullptr },
		{ TEXT("PostColor"), TEXT("Corner post colour"), nullptr },
		{ TEXT("CornerJointColor"), TEXT("Corner joint colour"), nullptr },
		{ TEXT("MatLogoTexture"), TEXT("Mat logo texture"), TEXT("Texture shown on the mat. Its transparent parts show the mat.") },
		{ TEXT("OctagonFadeAmount"), TEXT("Cage visibility towards the camera"), TEXT("How much of the cage's near side stays visible: 0 = gone, 1 = solid, -1 = the mod's own setting.") },
		{ TEXT("RopeDistance"), TEXT("Ring size (centre to ropes, cm)"), nullptr },
		{ TEXT("Rotation"), TEXT("Turn the ring (degrees)"), nullptr },
		{ TEXT("PostInset"), TEXT("Move corner posts inwards (cm)"), nullptr },
		{ TEXT("PadOutset"), TEXT("Move turnbuckle pads outwards (cm)"), nullptr },
		{ TEXT("RopeOutset"), TEXT("Move ropes outwards (cm)"), nullptr },
		{ TEXT("StepAngle1"), TEXT("Direction of the first steps (degrees)"), nullptr },
		{ TEXT("StepAngle2"), TEXT("Direction of the second steps (degrees)"), nullptr },
		{ TEXT("MatUvTurn"), TEXT("Turn the mat texture (0/90/180/270)"), nullptr },
		{ TEXT("RingSides"), TEXT("Ring sides (set by the tool)"), nullptr },
		{ TEXT("ArenaLevelName"), TEXT("Arena level name (empty = this level)"), nullptr },
	};

	const FRingLookLabel RingLookEndings[] = {
		{ TEXT("TextureParameter"), TEXT("texture slot name"), TEXT("Which texture of the game's material yours replaces. Empty = picked for you.") },
		{ TEXT("MaterialSlot"), TEXT("material slot number"), TEXT("Which material slot of the model is changed. 0 = the first.") },
		{ TEXT("Original"), TEXT("game material (set by the tool)"), nullptr },
		{ TEXT("Result"), TEXT("final material (set by the tool)"), nullptr },
		{ TEXT("EditMaterial"), TEXT("Create an Arena item"), TEXT("The item picked in the Create an Arena items grid above.") },
		{ TEXT("BlendColor"), TEXT("colour"), TEXT("Tints the part. How strongly depends on its material.") },
		{ TEXT("BlendTexture"), TEXT("logo/pattern texture"), TEXT("Texture laid over the part. Its transparent parts show what is below.") },
		{ TEXT("Texture"), TEXT("texture"), TEXT("Replaces the design with your texture, on the game's material, or on the Create an Arena item you picked. An item picked for just one corner or side keeps its own look.") },
		{ TEXT("Material"), TEXT("material"), TEXT("A finished material that replaces the whole look. Used instead of the texture when both are set.") },
		{ TEXT("Color"), TEXT("colour"), nullptr },
		{ TEXT("Class"), TEXT("model"), TEXT("None = same as the rest of the ring.") },
	};

	FString RingLookPartName(const FString& Part)
	{
		static const TPair<FString, FString> Names[] = {
			TPair<FString, FString>(TEXT("Mat"), TEXT("Mat")),
			TPair<FString, FString>(TEXT("Apron"), TEXT("Apron")),
			TPair<FString, FString>(TEXT("Turnbuckle"), TEXT("Pads")),
			TPair<FString, FString>(TEXT("Post"), TEXT("Post")),
			TPair<FString, FString>(TEXT("Rope"), TEXT("Rope")),
			TPair<FString, FString>(TEXT("TurnbuckleRow1"), TEXT("Top pad")),
			TPair<FString, FString>(TEXT("TurnbuckleRow2"), TEXT("Middle pad")),
			TPair<FString, FString>(TEXT("TurnbuckleRow3"), TEXT("Bottom pad")),
			TPair<FString, FString>(TEXT("Row1"), TEXT("Top pad")),
			TPair<FString, FString>(TEXT("Row2"), TEXT("Middle pad")),
			TPair<FString, FString>(TEXT("Row3"), TEXT("Bottom pad")),
			TPair<FString, FString>(TEXT("OctagonSteel"), TEXT("Cage frame")),
			TPair<FString, FString>(TEXT("OctagonPadding"), TEXT("Cage padding")),
			TPair<FString, FString>(TEXT("OctagonCornerPads"), TEXT("Cage corner pads")),
			TPair<FString, FString>(TEXT("OctagonNet"), TEXT("Cage net")),
		};
		for (const TPair<FString, FString>& Entry : Names)
		{
			if (Entry.Key == Part)
			{
				return Entry.Value;
			}
		}
		if (Part.StartsWith(TEXT("ApronSide")))
		{
			return TEXT("Side ") + Part.Mid(9);
		}
		if (Part.StartsWith(TEXT("Corner")) && Part.Len() > 7 && FChar::IsDigit(Part[6]))
		{
			return RingLookPartName(Part.Mid(7));
		}
		return FName::NameToDisplayString(Part, false);
	}

	void RingLookLabel(IDetailPropertyRow& Row, const FString& Name)
	{
		for (const FRingLookLabel& Entry : RingLookLabels)
		{
			if (Name == Entry.Name)
			{
				Row.DisplayName(FText::FromString(Entry.Label));
				if (Entry.Tip)
				{
					Row.ToolTip(FText::FromString(Entry.Tip));
				}
				return;
			}
		}
		for (const FRingLookLabel& Entry : RingLookEndings)
		{
			if (Name.EndsWith(Entry.Name))
			{
				const FString Part = RingLookPartName(Name.LeftChop(FCString::Strlen(Entry.Name)));
				Row.DisplayName(FText::FromString(Part + TEXT(" ") + Entry.Label));
				if (Entry.Tip)
				{
					Row.ToolTip(FText::FromString(Entry.Tip));
				}
				return;
			}
		}
	}

	class FRingLookLayout : public IDetailCustomization
	{
	public:
		explicit FRingLookLayout(const TSharedRef<FRingLookFilter>& InFilter)
			: Filter(InFilter)
		{
		}

		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override
		{
			TArray<TWeakObjectPtr<UObject>> Objects;
			DetailBuilder.GetObjectsBeingCustomized(Objects);
			UObject* Look = Objects.Num() > 0 ? Objects[0].Get() : nullptr;
			if (!Look)
			{
				return;
			}
			for (const FRingLookGroup& Group : RingLookGroups)
			{
				for (TFieldIterator<FProperty> It(Look->GetClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
				{
					if (RingLookGroupOf(**It) == Group.Name && RingLookShows(**It, *Filter))
					{
						IDetailPropertyRow& Row = DetailBuilder.EditCategory(FName(Group.Title), FText::FromString(Group.Title), ECategoryPriority::Important)
							.AddProperty(It->GetFName(), Look->GetClass());
						RingLookLabel(Row, It->GetName());
					}
				}
			}
		}

	private:
		TSharedRef<FRingLookFilter> Filter;
	};
}

SRingLookPanel::~SRingLookPanel()
{
	if (bSpotMarked && GEditor && !IsEngineExitRequested())
	{
		UAEWArenaTools::MarkRingSpot(ItemKind, PadRow, 0);
	}
}

void SRingLookPanel::Construct(const FArguments& InArgs)
{
	FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	FDetailsViewArgs Args;
	Args.bAllowSearch = true;
	Args.bHideSelectionTip = true;
	Args.bShowOptions = false;
	Args.bUpdatesFromSelection = false;
	Args.bLockable = false;
	Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	Details = PropertyEditor.CreateDetailView(Args);
	const TSharedRef<FRingLookFilter> SharedFilter = Filter;
	Details->RegisterInstancedCustomPropertyLayout(AActor::StaticClass(), FOnGetDetailCustomizationInstance::CreateLambda([SharedFilter]()
	{
		return TSharedRef<IDetailCustomization>(MakeShared<FRingLookLayout>(SharedFilter));
	}));
	Details->SetIsPropertyVisibleDelegate(FIsPropertyVisible::CreateLambda([SharedFilter](const FPropertyAndParent& Entry)
	{
		const UClass* Owner = Entry.Property.GetOwnerClass();
		return !Owner || RingLookShows(Entry.Property, *SharedFilter);
	}));
	Details->OnFinishedChangingProperties().AddSP(this, &SRingLookPanel::ShowPickedColour);

	TSharedRef<SHorizontalBox> ShapeRow = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
		[
			SNew(STextBlock).Text(LOCTEXT("Ring", "Ring:"))
		];
	for (const int32 Sides : { 3, 4, 6, 8 })
	{
		ShapeRow->AddSlot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)[MakeShapeButton(Sides)];
	}
	const TAttribute<bool> bHasLook = TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return Shown.IsValid(); }));

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 8, 8, 4)[ShapeRow]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 0, 8, 6)
		[
			SNew(STextBlock).AutoWrapText(true).Text(this, &SRingLookPanel::GetStatusText)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 0, 8, 6)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 4, 0)
			[
				SNew(SBox)
				.Visibility_Lambda([this]() { return bArenaHasRing && LacksRings() ? EVisibility::Visible : EVisibility::Collapsed; })
				[
					AEWToolUI::MakePrimaryButton(LOCTEXT("Make", "Make missing rings"),
						LOCTEXT("MakeTip", "Makes the ring shapes this arena doesn't have yet. The ones it has stay as they are."),
						[this]() { MakeRings(false); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 4, 0)
			[
				AEWToolUI::MakeButton(LOCTEXT("Blueprint", "Open ring Blueprint"), LOCTEXT("BlueprintTip", "Move, resize or swap single parts of this ring."),
					[]() { UAEWArenaTools::OpenRingBlueprint(); }, bHasLook)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 4, 0)
			[
				SNew(SComboButton)
				.ContentPadding(FMargin(4.f, 2.f))
				.VAlign(VAlign_Center)
				.Visibility_Lambda([this]() { return bCanUseElsewhere ? EVisibility::Visible : EVisibility::Collapsed; })
				.ToolTipText(LOCTEXT("ElsewhereTip", "Puts what you changed on these rings on the game's own arenas as well."))
				.OnGetMenuContent(this, &SRingLookPanel::MakeArenaMenu)
				.ButtonContent()
				[
					SNew(STextBlock).Text(LOCTEXT("Elsewhere", "Use in the game's arenas"))
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SBox)
				.Visibility_Lambda([this]() { return Shapes.Num() > 0 ? EVisibility::Visible : EVisibility::Collapsed; })
				[
					AEWToolUI::MakeButton(LOCTEXT("Rebuild", "Rebuild rings..."),
						LOCTEXT("RebuildTip", "Makes all the rings again from the 4-sided one. Needed after changing the rope distance in the Arena Maker settings."),
						[this]() { MakeRings(true); })
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 0, 8, 6)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
			[
				MakeTickBox(LOCTEXT("NoRing", "No ring in this arena"),
					LOCTEXT("NoRingTip", "This arena never has a ring in game, whatever RING TYPE says (count-outs off). The rings stay in the map, hidden."),
					[this]() { return bNoRing; }, [](bool bOn) { UAEWArenaTools::SetArenaNoRing(bOn); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
			[
				SNew(SBox)
				.Visibility_Lambda([this]() { return Shapes.Num() > 0 ? EVisibility::Visible : EVisibility::Collapsed; })
				[
					MakeTickBox(LOCTEXT("Octagon", "Preview the MMA cage"),
						LOCTEXT("OctagonTip", "Editor only: shows this ring with the cage it gets in MMA RULES matches. Nothing is built into the ring."),
						[this]() { return bOctagon; }, [](bool bOn) { UAEWArenaTools::SetOctagonPreview(bOn); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				MakeTickBox(LOCTEXT("Everything", "Show everything"), LOCTEXT("EverythingTip", "Also show the settings most arenas don't need."),
					[this]() { return Filter->bEverything; }, [this](bool bOn)
					{
						Filter->bEverything = bOn;
						Details->ForceRefresh();
					})
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 0, 8, 6)
		[
			SNew(SExpandableArea)
			.Visibility_Lambda([this]() { return Shown.IsValid() ? EVisibility::Visible : EVisibility::Collapsed; })
			.AreaTitle(LOCTEXT("ItemPicker", "Create an Arena items"))
			.BodyContent()[MakeItemPicker()]
		]
		+ SVerticalBox::Slot().FillHeight(1.f)[Details.ToSharedRef()]
	];
	ShowCurrentLook();
	RegisterActiveTimer(0.5f, FWidgetActiveTimerDelegate::CreateSP(this, &SRingLookPanel::Update));
}

TSharedRef<SWidget> SRingLookPanel::MakeShapeButton(int32 Sides)
{
	return SNew(SCheckBox)
		.Style(FEditorStyle::Get(), "RadioButton")
		.IsEnabled_Lambda([this, Sides]() { return Shapes.Contains(Sides); })
		.IsChecked_Lambda([this, Sides]() { return Shapes.Num() > 0 && Filter->Sides == Sides ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([this, Sides](ECheckBoxState)
		{
			UAEWArenaTools::SetRingShape(Sides);
			ShowCurrentLook();
		})
		[
			SNew(STextBlock).Text(FText::Format(LOCTEXT("Sides", "{0} sides"), Sides))
		];
}

TSharedRef<SWidget> SRingLookPanel::MakeTickBox(const FText& Label, const FText& Tip, TFunction<bool()> Read, TFunction<void(bool)> Write)
{
	return SNew(SCheckBox)
		.ToolTipText(Tip)
		.IsChecked_Lambda([Read]() { return Read() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([this, Write](ECheckBoxState State)
		{
			Write(State == ECheckBoxState::Checked);
			ShowCurrentLook();
		})
		[
			SNew(STextBlock).Text(Label)
		];
}

TSharedRef<SWidget> SRingLookPanel::MakeArenaMenu()
{
	const TArray<FString> Arenas = UAEWArenaTools::OtherGameArenas();
	TArray<FString> Used;
	for (const FString& Arena : Arenas)
	{
		if (UAEWArenaTools::ArenaUsesTheseRings(Arena))
		{
			Used.Add(Arena);
		}
	}
	FMenuBuilder Menu(true, nullptr);
	auto AddEntry = [&Menu](const FText& Name, const TArray<FString>& Names, bool bOn)
	{
		Menu.AddMenuEntry(Name, FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([Names, bOn]() { UAEWArenaTools::UseRingsInArenas(Names, !bOn); }), FCanExecuteAction(),
				FIsActionChecked::CreateLambda([bOn]() { return bOn; })),
			NAME_None, EUserInterfaceActionType::ToggleButton);
	};
	AddEntry(LOCTEXT("AllArenas", "All"), Arenas, Used.Num() == Arenas.Num());
	Menu.AddMenuSeparator();
	for (const FString& Arena : Arenas)
	{
		AddEntry(FText::FromString(Arena.Replace(TEXT("_"), TEXT(" "))), { Arena }, Used.Contains(Arena));
	}
	return Menu.MakeWidget();
}

TSharedRef<SWidget> SRingLookPanel::MakeItemPicker()
{
	struct FKindName
	{
		EAEWRingItemKind Kind;
		FText Name;
	};
	const FKindName Kinds[] = {
		{ EAEWRingItemKind::TurnbuckleCover, LOCTEXT("ItemPads", "Turnbuckle covers") },
		{ EAEWRingItemKind::Apron, LOCTEXT("ItemAprons", "Aprons") },
		{ EAEWRingItemKind::Mat, LOCTEXT("ItemMats", "Mat") },
	};
	const FText Rows[] = { LOCTEXT("PadAll", "All"), LOCTEXT("PadTop", "Top"), LOCTEXT("PadMiddle", "Middle"), LOCTEXT("PadBottom", "Bottom") };
	TSharedRef<SHorizontalBox> KindRow = SNew(SHorizontalBox);
	for (const FKindName& Entry : Kinds)
	{
		const EAEWRingItemKind Kind = Entry.Kind;
		KindRow->AddSlot().AutoWidth().Padding(0, 0, 12, 0)
		[
			SNew(SCheckBox)
			.Style(FEditorStyle::Get(), "RadioButton")
			.IsChecked_Lambda([this, Kind]() { return bItemsShown && ItemKind == Kind ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this, Kind](ECheckBoxState) { ShowItems(Kind); })
			[
				SNew(STextBlock).Text(Entry.Name)
			]
		];
	}
	TSharedRef<SHorizontalBox> PadBox = SNew(SHorizontalBox)
		.Visibility_Lambda([this]()
		{
			return bItemsShown && ItemKind == EAEWRingItemKind::TurnbuckleCover ? EVisibility::Visible : EVisibility::Collapsed;
		});
	for (int32 Index = 0; Index < 4; ++Index)
	{
		PadBox->AddSlot().AutoWidth().Padding(0, 0, 12, 0)
		[
			SNew(SCheckBox)
			.Style(FEditorStyle::Get(), "RadioButton")
			.IsChecked_Lambda([this, Index]() { return PadRow == Index ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this, Index](ECheckBoxState)
			{
				PadRow = Index;
				ShowCurrentLook();
			})
			[
				SNew(STextBlock).Text(Rows[Index])
			]
		];
	}
	TSharedRef<SHorizontalBox> SpotBox = SNew(SHorizontalBox)
		.Visibility_Lambda([this]() { return bItemsShown && ItemKind != EAEWRingItemKind::Mat ? EVisibility::Visible : EVisibility::Collapsed; })
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)
		[
			SNew(STextBlock).Text_Lambda([this]()
			{
				return ItemKind == EAEWRingItemKind::Apron ? LOCTEXT("SpotSide", "Side:") : LOCTEXT("SpotCorner", "Corner:");
			})
		];
	for (int32 Index = 0; Index <= 8; ++Index)
	{
		SpotBox->AddSlot().AutoWidth().Padding(0, 0, 12, 0)
		[
			SNew(SCheckBox)
			.Style(FEditorStyle::Get(), "RadioButton")
			.Visibility_Lambda([this, Index]() { return Index <= Filter->Sides ? EVisibility::Visible : EVisibility::Collapsed; })
			.IsChecked_Lambda([this, Index]() { return Spot == Index ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this, Index](ECheckBoxState) { PickSpot(Index); })
			[
				SNew(STextBlock).Text(Index == 0 ? LOCTEXT("SpotAll", "All") : FText::AsNumber(Index))
			]
		];
	}
	SpotBox->AddSlot().AutoWidth()
	[
		SNew(SButton)
		.Text(LOCTEXT("SpotClear", "Same as the rest"))
		.ToolTipText(LOCTEXT("SpotClearTip", "Takes this corner's or side's own item off again."))
		.Visibility_Lambda([this]() { return bSpotHasOwnItem ? EVisibility::Visible : EVisibility::Collapsed; })
		.OnClicked_Lambda([this]()
		{
			UAEWArenaTools::ClearRingSpot(ItemKind, Spot);
			ShowCurrentLook();
			Details->ForceRefresh();
			return FReply::Handled();
		})
	];
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(4)[KindRow]
		+ SVerticalBox::Slot().AutoHeight().Padding(4)[SpotBox]
		+ SVerticalBox::Slot().AutoHeight().Padding(4)[PadBox]
		+ SVerticalBox::Slot().AutoHeight().Padding(4, 0)
		[
			SNew(STextBlock).AutoWrapText(true).Text(this, &SRingLookPanel::GetItemsNote)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SAssignNew(ItemArea, SBox)
			.HeightOverride(260.f)
			.Visibility_Lambda([this]() { return Tiles.Num() > 0 ? EVisibility::Visible : EVisibility::Collapsed; })
		];
}

void SRingLookPanel::PickSpot(int32 NewSpot)
{
	Spot = NewSpot;
	if (GEditor)
	{
		GEditor->SelectNone(true, true);
	}
	ShowCurrentLook();
}

void SRingLookPanel::ShowItems(EAEWRingItemKind Kind)
{
	Spot = Kind == ItemKind ? Spot : 0;
	ItemKind = Kind;
	bItemsShown = true;
	MissingItems = 0;
	ItemArea->SetContent(SNullWidget::NullWidget);
	Tiles.Reset();
	TSharedRef<SWrapBox> Wrap = SNew(SWrapBox).UseAllottedSize(true);
	for (const FAEWRingItem& Item : UAEWArenaTools::RingItems(Kind))
	{
		if (!Item.bInProject)
		{
			++MissingItems;
			continue;
		}
		TSharedRef<FRingItemTile> Tile = MakeShared<FRingItemTile>();
		Tile->Item = Item;
		if (UTexture* Picture = UAEWArenaTools::RingItemPicture(Item))
		{
			Tile->Picture.Reset(Picture);
			Tile->Brush.SetResourceObject(Picture);
			Tile->Brush.ImageSize = FVector2D(72.f, 72.f);
		}
		Tiles.Add(Tile);
		Wrap->AddSlot().Padding(2)[MakeItemTile(Tile)];
	}
	ItemArea->SetContent(SNew(SScrollBox) + SScrollBox::Slot()[Wrap]);
	ShowCurrentLook();
}

TSharedRef<SWidget> SRingLookPanel::MakeItemTile(TSharedRef<FRingItemTile> Tile)
{
	const FText Name = FText::FromString(Tile->Item.Name);
	const FString Package = FPackageName::ObjectPathToPackageName(Tile->Item.Material);
	TSharedRef<SWidget> Content = SNew(STextBlock).Text(Name).AutoWrapText(true);
	if (Tile->Picture.IsValid())
	{
		Content = SNew(SImage).Image(&Tile->Brush);
	}
	return SNew(SButton)
		.ToolTipText(Name)
		.ContentPadding(FMargin(2.f))
		.ButtonColorAndOpacity_Lambda([this, Package]()
		{
			return FSlateColor(CurrentItem == Package ? FLinearColor(1.f, 0.6f, 0.1f) : FLinearColor(0.25f, 0.25f, 0.25f));
		})
		.OnClicked_Lambda([this, Tile]()
		{
			UAEWArenaTools::SetRingItem(ItemKind, PadRow, Spot, Tile->Item);
			ShowCurrentLook();
			Details->ForceRefresh();
			return FReply::Handled();
		})
		[
			SNew(SBox).WidthOverride(72.f).HeightOverride(72.f)[Content]
		];
}

FText SRingLookPanel::GetItemsNote() const
{
	if (!bItemsShown)
	{
		return LOCTEXT("ItemsPick", "Choose a part to see its items. Click one to put it on the ring.");
	}
	if (MissingItems > 0)
	{
		return FText::Format(LOCTEXT("ItemsMissing",
			"{0} items are left out because the game's files for them aren't in this project. Drag Claude\\ArenaTemplate\\RingItems onto copy_assets.bat to add them, then choose the part again."),
			MissingItems);
	}
	return Tiles.Num() > 0 ? FText::GetEmpty() : LOCTEXT("ItemsNone", "The game's item list for this part wasn't found in this project.");
}

bool SRingLookPanel::LacksRings() const
{
	return Shapes.Num() == 0 || !Shapes.Contains(3);
}

void SRingLookPanel::MakeRings(bool bRebuild)
{
	bool bDefaultLook = false;
	if (bRebuild)
	{
		const EAppReturnType::Type Answer = FMessageDialog::Open(EAppMsgType::YesNoCancel, LOCTEXT("RebuildAsk",
			"Make all of this arena's rings again from the 4-sided one. Keep the textures, models and colours you picked?\n\nYes = keep them\nNo = back to the arena's default look, on every shape\n\nChanges made inside the ring Blueprints are not carried over; the old Blueprints stay in the RingType folder."));
		if (Answer != EAppReturnType::Yes && Answer != EAppReturnType::No)
		{
			return;
		}
		bDefaultLook = Answer == EAppReturnType::No;
	}
	UAEWArenaTools::MakeArenaRings(bRebuild, bDefaultLook);
	ShowCurrentLook();
}

EActiveTimerReturnType SRingLookPanel::Update(double CurrentTime, float DeltaTime)
{
	ShowCurrentLook();
	return EActiveTimerReturnType::Continue;
}

void SRingLookPanel::ShowCurrentLook()
{
	Shapes = UAEWArenaTools::RingShapes();
	bArenaHasRing = UAEWArenaTools::ArenaHasRing();
	bNoRing = UAEWArenaTools::IsArenaNoRing();
	bCanUseElsewhere = Shapes.Num() > 0 && UAEWArenaTools::CurrentRingLook() != nullptr;
	bOctagon = UAEWArenaTools::IsOctagonPreviewed();
	CurrentItem = bItemsShown ? UAEWArenaTools::CurrentRingItem(ItemKind, PadRow, Spot) : FString();
	bSpotHasOwnItem = bItemsShown && Spot > 0 && UAEWArenaTools::RingSpotHasOwnItem(ItemKind, Spot);
	AActor* Look = UAEWArenaTools::CurrentRingLook();
	const int32 Sides = UAEWArenaTools::CurrentRingShape();
	Spot = Spot <= Sides ? Spot : 0;
	const bool bMark = Look && bItemsShown && Spot > 0 && ItemKind != EAEWRingItemKind::Mat;
	if (bMark || bSpotMarked)
	{
		UAEWArenaTools::MarkRingSpot(ItemKind, PadRow, bMark ? Spot : 0);
		bSpotMarked = bMark;
	}
	if (Look == Shown.Get() && Look && Sides == Filter->Sides)
	{
		return;
	}
	if (!Look && Shown.IsExplicitlyNull())
	{
		return;
	}
	Filter->Sides = Sides;
	Shown = Look;
	Details->SetObject(Look, true);
}

void SRingLookPanel::ShowPickedColour(const FPropertyChangedEvent& Event)
{
	AActor* Look = Shown.Get();
	const FStructProperty* Property = CastField<FStructProperty>(Event.MemberProperty);
	if (!Look || !Property || Property->Struct != TBaseStructure<FLinearColor>::Get() || !Look->GetClass()->IsChildOf(Property->GetOwnerClass()))
	{
		return;
	}
	FLinearColor& Colour = *Property->ContainerPtrToValuePtr<FLinearColor>(Look);
	if (Colour.A <= 0.f && (Colour.R > 0.f || Colour.G > 0.f || Colour.B > 0.f))
	{
		Look->Modify();
		Colour.A = 1.f;
	}
}

FText SRingLookPanel::GetStatusText() const
{
	if (!bArenaHasRing)
	{
		return LOCTEXT("NoArena", "Open an arena that has a ring to change it here.");
	}
	if (Shapes.Num() == 0)
	{
		return LOCTEXT("NoRings", "This arena only has its plain ring. Press Make missing rings to get a 3, 4, 6 and 8 sided one you can change.");
	}
	if (bNoRing)
	{
		return LOCTEXT("RingOff", "This arena is set to have no ring, so the rings are hidden. Untick No ring in this arena to bring them back.");
	}
	return LOCTEXT("Editing", "In game the ring that matches RING TYPE is used. Changes show in the level straight away. Save the level as well.");
}

#undef LOCTEXT_NAMESPACE
