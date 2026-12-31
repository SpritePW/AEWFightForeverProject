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
		{ TEXT("ApronClass"), TEXT("Apron model"), TEXT("Apron on every side. None = keep.") },
		{ TEXT("RingMatClass"), TEXT("Mat model"), TEXT("Ring mat. None = keep.") },
		{ TEXT("TurnbuckleRow1Class"), TEXT("Top pad model"), TEXT("Top pad in every corner. None = keep.") },
		{ TEXT("TurnbuckleRow2Class"), TEXT("Middle pad model"), TEXT("Middle pad in every corner. None = keep.") },
		{ TEXT("TurnbuckleRow3Class"), TEXT("Bottom pad model"), TEXT("Bottom pad in every corner. None = keep.") },
		{ TEXT("CornerPostClass"), TEXT("Corner post model"), TEXT("Post in every corner. None = keep.") },
		{ TEXT("CornerJointClass"), TEXT("Corner joint model"), TEXT("Metal parts between ropes and posts. None = keep.") },
		{ TEXT("Rope1Color"), TEXT("Top rope colour"), TEXT("Alpha 0 = keep.") },
		{ TEXT("Rope2Color"), TEXT("Middle rope colour"), TEXT("Alpha 0 = keep.") },
		{ TEXT("Rope3Color"), TEXT("Bottom rope colour"), TEXT("Alpha 0 = keep.") },
		{ TEXT("PostColor"), TEXT("Corner post colour"), TEXT("Alpha 0 = keep.") },
		{ TEXT("CornerJointColor"), TEXT("Corner joint colour"), TEXT("Alpha 0 = keep.") },
		{ TEXT("MatLogoTexture"), TEXT("Mat logo texture"), TEXT("Logo on the mat. Transparent parts show the mat.") },
		{ TEXT("OctagonFadeAmount"), TEXT("Cage visibility towards the camera"), TEXT("Near side of the cage: 0 = hidden, 1 = solid, -1 = default.") },
		{ TEXT("RopeDistance"), TEXT("Ring size (centre to ropes, cm)"), TEXT("200-500. For 6 and 8 sides.") },
		{ TEXT("Rotation"), TEXT("Turn the ring (degrees)"), TEXT("Turns the shape.") },
		{ TEXT("PostInset"), TEXT("Move corner posts inwards (cm)"), TEXT("Default 51.") },
		{ TEXT("PadOutset"), TEXT("Move turnbuckle pads outwards (cm)"), TEXT("Default 16.") },
		{ TEXT("RopeOutset"), TEXT("Move ropes outwards (cm)"), TEXT("Default 16.") },
		{ TEXT("StepAngle1"), TEXT("Direction of the first steps (degrees)"), TEXT("Steps go to the nearest corner.") },
		{ TEXT("StepAngle2"), TEXT("Direction of the second steps (degrees)"), TEXT("Steps go to the nearest corner.") },
		{ TEXT("MatUvTurn"), TEXT("Turn the mat texture (0/90/180/270)"), TEXT("Turns the mat's texture.") },
		{ TEXT("RingSides"), TEXT("Ring sides (set by the tool)"), TEXT("Ring this look belongs to.") },
		{ TEXT("ArenaLevelName"), TEXT("Arena level name (empty = this level)"), TEXT("Level this look is for.") },
	};

	const FRingLookLabel RingLookEndings[] = {
		{ TEXT("TextureParameter"), TEXT("texture slot name"), TEXT("Material texture to replace. Empty = automatic.") },
		{ TEXT("MaterialSlot"), TEXT("material slot number"), TEXT("Material slot to change. 0 = first.") },
		{ TEXT("Original"), TEXT("game material (set by the tool)"), TEXT("Clear to read it again.") },
		{ TEXT("Result"), TEXT("final material (set by the tool)"), TEXT("Material used in game.") },
		{ TEXT("EditMaterial"), TEXT("Create an Arena item"), TEXT("Item picked in the grid above.") },
		{ TEXT("BlendColor"), TEXT("colour"), TEXT("Tint. Alpha 0 = keep.") },
		{ TEXT("BlendTexture"), TEXT("logo/pattern texture"), TEXT("Texture laid over the part.") },
		{ TEXT("Texture"), TEXT("texture"), TEXT("Replaces the part's texture.") },
		{ TEXT("Material"), TEXT("material"), TEXT("Replaces the whole material. Used instead of the texture.") },
		{ TEXT("Color"), TEXT("colour"), TEXT("Alpha 0 = keep.") },
		{ TEXT("Class"), TEXT("model"), TEXT("None = same as the rest.") },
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
						LOCTEXT("MakeTip", "Make the ring shapes this arena doesn't have yet."),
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
				.Visibility_Lambda([this]() { return bArenaHasRing ? EVisibility::Visible : EVisibility::Collapsed; })
				.ToolTipText(LOCTEXT("TemplateRingTip", "Give this arena the ring of one of the templates."))
				.OnGetMenuContent(this, &SRingLookPanel::MakeTemplateMenu)
				.ButtonContent()
				[
					SNew(STextBlock).Text(LOCTEXT("TemplateRing", "Use a template's ring"))
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 4, 0)
			[
				SNew(SComboButton)
				.ContentPadding(FMargin(4.f, 2.f))
				.VAlign(VAlign_Center)
				.Visibility_Lambda([this]() { return bCanUseElsewhere ? EVisibility::Visible : EVisibility::Collapsed; })
				.ToolTipText(LOCTEXT("ElsewhereTip", "Copy these ring looks to the game's own arenas."))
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
						LOCTEXT("RebuildTip", "Make every shape again from the 4-sided ring. Your textures, models and colours stay."),
						[this]() { MakeRings(true); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0, 0, 0)
			[
				SNew(SBox)
				.Visibility_Lambda([this]() { return Shapes.Num() > 0 ? EVisibility::Visible : EVisibility::Collapsed; })
				[
					AEWToolUI::MakeDangerButton(LOCTEXT("Reset", "Reset to default..."),
						LOCTEXT("ResetTip", "Take off everything you picked for this arena's ring and go back to its default look, on every shape."),
						[this]() { ResetRings(); })
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(8, 0, 8, 6)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
			[
				MakeTickBox(LOCTEXT("NoRing", "No ring in this arena"),
					LOCTEXT("NoRingTip", "Never show a ring in this arena. Turns count-outs off."),
					[this]() { return bNoRing; }, [](bool bOn) { UAEWArenaTools::SetArenaNoRing(bOn); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 16, 0)
			[
				SNew(SBox)
				.Visibility_Lambda([this]() { return Shapes.Num() > 0 ? EVisibility::Visible : EVisibility::Collapsed; })
				[
					MakeTickBox(LOCTEXT("Octagon", "Preview the MMA cage"),
						LOCTEXT("OctagonTip", "Show the MMA Rules cage. Editor only."),
						[this]() { return bOctagon; }, [](bool bOn) { UAEWArenaTools::SetOctagonPreview(bOn); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				MakeTickBox(LOCTEXT("Everything", "Show everything"), LOCTEXT("EverythingTip", "Show rarely used settings too."),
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

TSharedRef<SWidget> SRingLookPanel::MakeTemplateMenu()
{
	FMenuBuilder Menu(true, nullptr);
	for (const FString& Map : UAEWArenaTools::RingTemplates())
	{
		FString Short = FPackageName::GetShortName(Map);
		Short.RemoveFromEnd(TEXT("_Template"));
		const FText Name = FText::FromString(Short.Replace(TEXT("_"), TEXT(" ")));
		Menu.AddMenuEntry(Name, FText::FromString(Map), FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([this, Map, Name]() { UseTemplateRing(Map, Name); })));
	}
	return Menu.MakeWidget();
}

void SRingLookPanel::UseTemplateRing(const FString& Map, const FText& Name)
{
	const FText Title = LOCTEXT("TemplateRingTitle", "Use a template's ring");
	const FText Question = FText::Format(LOCTEXT("TemplateRingAsk",
		"Give this arena the ring of {0}?\n\nIts mat, aprons, ropes, posts, turnbuckle covers and steps replace the ones here, on every shape. Everything you picked in the Ring Editor for this arena is taken off, and changes made inside the ring Blueprints are not carried over.\n\nThis can't be undone."), Name);
	if (FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, Question, &Title) != EAppReturnType::Yes)
	{
		return;
	}
	if (!UAEWArenaTools::UseTemplateRing(Map))
	{
		FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("TemplateRingFailed", "The ring could not be changed. The Output Log says why."), &Title);
	}
	ShowCurrentLook();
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
		.ToolTipText(LOCTEXT("SpotClearTip", "Remove this corner's or side's own item."))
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
	if (bRebuild)
	{
		const EAppReturnType::Type Answer = FMessageDialog::Open(EAppMsgType::OkCancel, LOCTEXT("RebuildAsk",
			"Make all of this arena's rings again from the 4-sided one? The textures, models and colours you picked stay.\n\nChanges made inside the ring Blueprints are not carried over; the old Blueprints stay in the RingType folder."));
		if (Answer != EAppReturnType::Ok)
		{
			return;
		}
	}
	UAEWArenaTools::MakeArenaRings(bRebuild, false);
	ShowCurrentLook();
}

void SRingLookPanel::ResetRings()
{
	const FText Title = LOCTEXT("ResetTitle", "Reset the ring to default");
	const EAppReturnType::Type Answer = FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, LOCTEXT("ResetAsk",
		"Put this arena's ring back to its default look?\n\nEvery texture, model, colour and Create an Arena item you picked is taken off, on every shape. Changes made inside the ring Blueprints are not carried over; the old Blueprints stay in the RingType folder.\n\nThis can't be undone."), &Title);
	if (Answer != EAppReturnType::Yes)
	{
		return;
	}
	UAEWArenaTools::MakeArenaRings(true, true);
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
