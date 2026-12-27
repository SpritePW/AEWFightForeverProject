#include "SEditPartMaker.h"
#include "EditPartMakerSettings.h"
#include "OldModImporter.h"
#include "NewModelImporter.h"

#include "AssetThumbnail.h"
#include "ContentBrowserModule.h"
#include "DesktopPlatformModule.h"
#include "EditorDirectories.h"
#include "EditorStyleSet.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "IContentBrowserSingleton.h"
#include "ISettingsModule.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "PropertyCustomizationHelpers.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/STextComboBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/SNullWidget.h"
#include "AEWToolUI.h"
#include "AEWTableUtils.h"

#define LOCTEXT_NAMESPACE "AEWEditPartMaker"

namespace EditPartMakerColumns
{
	static const FName Row(TEXT("Row"));
	static const FName PartsID(TEXT("PartsID"));
	static const FName Slot(TEXT("Slot"));
	static const FName Label(TEXT("Label"));
}

class SEditPartListRow : public SMultiColumnTableRow<TSharedPtr<FEditPartListItem>>
{
public:
	SLATE_BEGIN_ARGS(SEditPartListRow) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& Owner, TSharedPtr<FEditPartListItem> InItem)
	{
		Item = InItem;
		SMultiColumnTableRow<TSharedPtr<FEditPartListItem>>::Construct(FSuperRowType::FArguments(), Owner);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& Column) override
	{
		FString Text;
		if (Column == EditPartMakerColumns::Row) Text = Item->Row;
		else if (Column == EditPartMakerColumns::PartsID) Text = Item->PartsID;
		else if (Column == EditPartMakerColumns::Slot) Text = Item->Slot;
		else Text = Item->bMissing ? Item->Label + TEXT(" (files missing)") : Item->Label;
		return SNew(SBox).Padding(FMargin(4.f, 1.f))[ SNew(STextBlock).Text(FText::FromString(Text)) ];
	}

private:
	TSharedPtr<FEditPartListItem> Item;
};

void SEditPartMaker::Construct(const FArguments& InArgs)
{
	ThumbnailPool = MakeShareable(new FAssetThumbnailPool(16));
	Request.ThumbnailPath = GetDefault<UEditPartMakerSettings>()->DefaultThumbnail.ToString();
	Request.CompatibleCategory = TEXT("---");
	Request.WACategory = TEXT("None");

	TSharedRef<SWidget> Toolbar = AEWToolUI::MakeToolbar(
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("NewPart", "New part"), LOCTEXT("NewPartTip", "Empty the fields to make another part."),
				[this]() { if (ConfirmDiscard()) StartNew(); })
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("UseSelected", "Use selected mesh"), LOCTEXT("UseSelectedTip", "Use the mesh selected in the Content Browser."),
				[this]() { UseContentBrowserSelection(); })
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("ImportNew", "Import new model..."),
				LOCTEXT("ImportNewTip", "Bring in a model rigged on the AEW skeleton (.fbx), with its folders, textures and materials. Put the textures in a folder called textures next to the FBX, named after the material slots: top_color, top_nrm, top_orm. Then check the fields and Make part."),
				[this]() { ImportNewModel(); }, TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return Tables.IsUsable(); })))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("ImportOld", "Import old mod..."),
				LOCTEXT("ImportOldTip", "Bring in the model and materials of a packed mod that replaced a game part (.utoc). One mod: check the fields, then Make part. Several: their parts are made right away, all in the chunk set under Packaging if there is one."),
				[this]() { ImportOldMods(); }, TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return Tables.IsUsable(); })))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("Reload", "Reload tables"), LOCTEXT("ReloadTip", "Reload the tables named in the settings."),
				[this]() { ReloadTables(); })
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(16, 0, 4, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("Check", "Check"), LOCTEXT("CheckTip", "Validate the fields without changing anything."),
				[this]() { CheckOnly(); })
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
		[
			SNew(SBox).Visibility_Lambda([this]() { return IsEditing() ? EVisibility::Collapsed : EVisibility::Visible; })
			[
				AEWToolUI::MakePrimaryButton(LOCTEXT("MakePartButton", "Make part"), LOCTEXT("MakePartTip", "Create the WA_ asset, parts row and unlock row."),
					[this]() { DoMake(); }, TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return Tables.IsUsable() && Request.Mesh.IsValid(); })))
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
		[
			SNew(SBox).Visibility_Lambda([this]() { return IsEditing() ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				AEWToolUI::MakePrimaryButton(LOCTEXT("SavePartButton", "Save changes"), LOCTEXT("SavePartTip", "Update the part selected in the list."),
					[this]() { DoMake(); }, TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return Tables.IsUsable() && Request.Mesh.IsValid() && !Request.SameAs(Saved); })))
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(16, 0, 4, 0)
		[
			AEWToolUI::MakeDangerButton(LOCTEXT("DeletePart", "Delete part..."),
				LOCTEXT("DeletePartTip", "Delete the parts selected in the list: their rows, unlocks and assets. Ctrl or Shift selects several."),
				[this]() { DeleteSelected(); }, TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return Tables.IsUsable() && ListView.IsValid() && ListView->GetNumItemsSelected() > 0; })))
		]
		+ SHorizontalBox::Slot().FillWidth(1.f)
		[
			SNullWidget::NullWidget
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(16, 0, 0, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("Settings", "Settings..."), LOCTEXT("SettingsTip", "Project Settings > Plugins > Edit Part Maker"),
				[this]() { OpenSettings(); })
		],
		TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SEditPartMaker::GetStatusText)));

	TSharedRef<SWidget> List = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
		[
			SNew(SSearchBox)
			.HintText(LOCTEXT("Search", "Filter parts"))
			.OnTextChanged_Lambda([this](const FText& Text) { FilterText = Text.ToString(); ApplyFilter(); })
		]
		+ SVerticalBox::Slot().FillHeight(1.f)
		[
			SAssignNew(ListView, SListView<TSharedPtr<FEditPartListItem>>)
			.ListItemsSource(&VisibleParts)
			.SelectionMode(ESelectionMode::Multi)
			.OnGenerateRow(this, &SEditPartMaker::OnGenerateRow)
			.OnSelectionChanged(this, &SEditPartMaker::OnPartSelected)
			.HeaderRow
			(
				SNew(SHeaderRow)
				+ SHeaderRow::Column(EditPartMakerColumns::Row).DefaultLabel(LOCTEXT("ColRow", "Row")).FillWidth(0.35f)
				+ SHeaderRow::Column(EditPartMakerColumns::PartsID).DefaultLabel(LOCTEXT("ColId", "Parts ID")).FillWidth(0.15f)
				+ SHeaderRow::Column(EditPartMakerColumns::Slot).DefaultLabel(LOCTEXT("ColSlot", "Slot")).FillWidth(0.2f)
				+ SHeaderRow::Column(EditPartMakerColumns::Label).DefaultLabel(LOCTEXT("ColLabel", "Label")).FillWidth(0.3f)
			)
		];

	TSharedRef<SWidget> Side = AEWToolUI::MakeSidePanel(
		SNew(SVerticalBox)

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakeSection(LOCTEXT("MeshSection", "Mesh"),
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("Mesh", "Skeletal mesh"),
						SNew(SObjectPropertyEntryBox)
						.AllowedClass(USkeletalMesh::StaticClass())
						.ObjectPath_Lambda([this]() { return Request.Mesh.IsValid() ? Request.Mesh->GetPathName() : FString(); })
						.OnObjectChanged_Lambda([this](const FAssetData& Asset)
						{
							USkeletalMesh* Mesh = Cast<USkeletalMesh>(Asset.GetAsset());
							if (IsEditing()) Request.Mesh = Mesh;
							else SetMesh(Mesh);
						})
						.ThumbnailPool(ThumbnailPool)
						.AllowClear(true)
						.DisplayThumbnail(true))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("Thumb", "Thumbnail"),
						SNew(SObjectPropertyEntryBox)
						.AllowedClass(UTexture2D::StaticClass())
						.ObjectPath_Lambda([this]() { return Request.ThumbnailPath; })
						.OnObjectChanged_Lambda([this](const FAssetData& Asset) { Request.ThumbnailPath = Asset.IsValid() ? Asset.ObjectPath.ToString() : FString(); })
						.ThumbnailPool(ThumbnailPool)
						.AllowClear(true))
				]
				+ SVerticalBox::Slot().AutoHeight()[ MakeRow(LOCTEXT("WAName", "Parts asset"),
					SNew(SBox).IsEnabled_Lambda([this]() { return !IsEditing(); })[ MakeTextField(&Request.WAName, LOCTEXT("WANameHint", "WA_...")) ]) ])
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakeSection(LOCTEXT("RowSection", "Part"),
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[ MakeRow(LOCTEXT("RowName", "Row name"),
					SNew(SBox).IsEnabled_Lambda([this]() { return !IsEditing(); })[ MakeTextField(&Request.RowName, LOCTEXT("RowNameHint", "e.g. MyPart_0001")) ],
					LOCTEXT("RowNameTip", "DataTable row name (no spaces). Can't be changed once the part is made.")) ]
				+ SVerticalBox::Slot().AutoHeight()[ MakeRow(LOCTEXT("Label", "Menu label"), MakeTextField(&Request.Label, LOCTEXT("LabelHint", "Name shown in the CAW menu"))) ]
				+ SVerticalBox::Slot().AutoHeight()[ MakeRow(LOCTEXT("Slot", "Edit slot"), SAssignNew(SlotCombo, STextComboBox).OptionsSource(&SlotOptions)
					.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type) { if (V.IsValid()) Request.Slot = *V; })) ]
				+ SVerticalBox::Slot().AutoHeight()[ MakeRow(LOCTEXT("Gender", "Gender"), SAssignNew(GenderCombo, STextComboBox).OptionsSource(&GenderOptions)
					.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type) { if (V.IsValid()) Request.Gender = *V; })) ]
				+ SVerticalBox::Slot().AutoHeight()[ MakeRow(LOCTEXT("Face", "Face type"), SAssignNew(FaceCombo, STextComboBox).OptionsSource(&FaceOptions)
					.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type) { if (V.IsValid()) Request.FaceType = *V; }),
					LOCTEXT("FaceTip", "Heads use one face type each; sharing merges them in the menu.")) ]
				+ SVerticalBox::Slot().AutoHeight()[ MakeRow(LOCTEXT("Attire", "Attire"), SAssignNew(AttireCombo, STextComboBox).OptionsSource(&AttireOptions)
					.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type) { if (V.IsValid()) Request.Attire = *V; })) ]
				+ SVerticalBox::Slot().AutoHeight()[ MakeRow(LOCTEXT("WACat", "Category"), SAssignNew(WACategoryCombo, STextComboBox).OptionsSource(&WACategoryOptions)
					.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type) { if (V.IsValid()) Request.WACategory = *V; }),
					LOCTEXT("WACatTip", "DT_PartsCategory row: which body sections are masked. None for heads.")) ]
				+ SVerticalBox::Slot().AutoHeight()[ MakeRow(LOCTEXT("CompatCat", "Compatible"), SAssignNew(CompatibleCombo, STextComboBox).OptionsSource(&CompatibleOptions)
					.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type) { if (V.IsValid()) Request.CompatibleCategory = *V; }),
					LOCTEXT("CompatTip", "CommpatiablePartsCategory. Usually ---.")) ])
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakeSection(LOCTEXT("IdSection", "IDs"),
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("PartsId", "Parts ID"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
						[
							SNew(SNumericEntryBox<int32>)
							.AllowSpin(false)
							.Value_Lambda([this]() { return TOptional<int32>(Request.PartsID); })
							.OnValueChanged_Lambda([this](int32 V) { Request.PartsID = V; })
							.OnValueCommitted_Lambda([this](int32 V, ETextCommit::Type) { Request.PartsID = V; })
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							AEWToolUI::MakeButton(LOCTEXT("SuggestParts", "Next free"), LOCTEXT("SuggestPartsTip", "Lowest free PartsID"),
								[this]() { SuggestIds(true, false); })
						],
						LOCTEXT("PartsIdTip", "Must be unique across all parts. Saved wrestlers find their parts by it."))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("UnlockId", "Unlock ID"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
						[
							SNew(SNumericEntryBox<int32>)
							.AllowSpin(false)
							.Value_Lambda([this]() { return TOptional<int32>(Request.UnlockID); })
							.OnValueChanged_Lambda([this](int32 V) { Request.UnlockID = V; })
							.OnValueCommitted_Lambda([this](int32 V, ETextCommit::Type) { Request.UnlockID = V; })
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							AEWToolUI::MakeButton(LOCTEXT("SuggestUnlock", "Next free"), LOCTEXT("SuggestUnlockTip", "Lowest free unlock ID in the custom range"),
								[this]() { SuggestIds(false, true); })
						],
						LOCTEXT("UnlockIdTip", "Gets its own default-unlocked unlock row."))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("Overwrite", "Update existing"),
						SNew(SCheckBox)
						.IsEnabled_Lambda([this]() { return !IsEditing(); })
						.IsChecked_Lambda([this]() { return Request.bOverwrite ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState S) { Request.bOverwrite = (S == ECheckBoxState::Checked); }),
						LOCTEXT("OverwriteTip", "Replace a row already in the parts table."))
				])
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakePackagingSection(&Request.ChunkID, [this]() { return EditPartMaker::LabelFor(Tables, Request); })
		]

		+ SVerticalBox::Slot().AutoHeight()
		[
			AEWToolUI::MakeSection(LOCTEXT("SettingsArea", "Settings"), AEWToolUI::MakeSettingsView(GetMutableDefault<UEditPartMakerSettings>()), true)
		]);

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ Toolbar ]
		+ SVerticalBox::Slot().FillHeight(1.f)[ AEWToolUI::MakeBody(List, Side, &LogText, 0.5f) ]
	];

	GetMutableDefault<UEditPartMakerSettings>()->OnSettingChanged().AddSP(this, &SEditPartMaker::OnSettingsChanged);
	ReloadTables();
	Saved = Request;
	AddLog(TEXT("Pick a skeletal mesh, check the fields, then Make part. To edit a part, select it in the list."));
}

TSharedRef<ITableRow> SEditPartMaker::OnGenerateRow(TSharedPtr<FEditPartListItem> Item, const TSharedRef<STableViewBase>& Owner)
{
	return SNew(SEditPartListRow, Owner, Item);
}

void SEditPartMaker::RefreshPartList()
{
	AllParts.Reset();
	if (Tables.Parts && Tables.Parts->GetRowStruct())
	{
		const UScriptStruct* Struct = Tables.Parts->GetRowStruct();
		auto Read = [Struct](const uint8* Row, const TCHAR* Field)
		{
			FProperty* Prop = AEWTables::FindField(Struct, Field);
			if (FTextProperty* Text = CastField<FTextProperty>(Prop))
			{
				return Text->GetPropertyValue_InContainer(Row).ToString();
			}
			FString Value = AEWTables::GetAsText(Struct, Row, Field);
			int32 Colon = INDEX_NONE;
			return Value.FindLastChar(TEXT(':'), Colon) ? Value.Mid(Colon + 1) : Value;
		};
		for (const TPair<FName, uint8*>& Pair : Tables.Parts->GetRowMap())
		{
			TSharedPtr<FEditPartListItem> Item = MakeShared<FEditPartListItem>();
			Item->Row = Pair.Key.ToString();
			Item->PartsID = Read(Pair.Value, TEXT("PartsID"));
			Item->Slot = Read(Pair.Value, TEXT("EditSlot"));
			Item->Label = Read(Pair.Value, TEXT("Label"));
			const FString Package = EditPartMaker::GetPartPackage(Tables, Pair.Key);
			Item->bMissing = Package.IsEmpty() || !FPackageName::DoesPackageExist(Package);
			AllParts.Add(Item);
		}
	}
	ApplyFilter();
	SelectEditedRow();
}

void SEditPartMaker::ApplyFilter()
{
	VisibleParts.Reset();
	for (const TSharedPtr<FEditPartListItem>& Item : AllParts)
	{
		if (FilterText.IsEmpty() || Item->Row.Contains(FilterText) || Item->Label.Contains(FilterText) || Item->Slot.Contains(FilterText) || Item->PartsID.Contains(FilterText))
		{
			VisibleParts.Add(Item);
		}
	}
	if (ListView.IsValid())
	{
		ListView->RequestListRefresh();
	}
}

void SEditPartMaker::SelectEditedRow()
{
	if (!ListView.IsValid() || !IsEditing())
	{
		return;
	}
	for (const TSharedPtr<FEditPartListItem>& Item : VisibleParts)
	{
		if (Item->Row == EditingRow)
		{
			ListView->SetSelection(Item, ESelectInfo::Direct);
			return;
		}
	}
}

void SEditPartMaker::OnPartSelected(TSharedPtr<FEditPartListItem> Item, ESelectInfo::Type How)
{
	if (How == ESelectInfo::Direct || !Item.IsValid())
	{
		return;
	}
	RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateLambda([this](double, float)
	{
		const TArray<TSharedPtr<FEditPartListItem>> Selected = ListView->GetSelectedItems();
		if (Selected.Num() == 1 && Selected[0]->Row != EditingRow)
		{
			const FString Row = Selected[0]->Row;
			if (ConfirmDiscard())
			{
				EditRow(Row);
			}
			else if (IsEditing())
			{
				SelectEditedRow();
			}
			else
			{
				ListView->ClearSelection();
			}
		}
		return EActiveTimerReturnType::Stop;
	}));
}

bool SEditPartMaker::ConfirmDiscard()
{
	if (Request.SameAs(Saved) || (!IsEditing() && !Request.Mesh.IsValid()))
	{
		return true;
	}
	const FText Question = IsEditing()
		? FText::Format(LOCTEXT("DiscardChanges", "{0} has changes that aren't saved. Discard them?"), FText::FromString(EditingRow))
		: FText::Format(LOCTEXT("DiscardNew", "The new part {0} isn't made yet. Discard what is in the fields?"), FText::FromString(Request.RowName));
	return FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, Question) == EAppReturnType::Yes;
}

void SEditPartMaker::StartNew()
{
	EditingRow.Reset();
	Request = FPartRequest();
	Request.Slot = TEXT("Suits");
	Request.Gender = TEXT("Any");
	Request.FaceType = TEXT("Default");
	Request.Attire = TEXT("Any");
	Request.WACategory = TEXT("None");
	Request.ThumbnailPath = GetDefault<UEditPartMakerSettings>()->DefaultThumbnail.ToString();
	ShowRequest();
	Saved = Request;
	if (ListView.IsValid())
	{
		ListView->ClearSelection();
	}
}

void SEditPartMaker::EditRow(const FString& Row)
{
	TArray<FString> Lines;
	FPartRequest Loaded;
	if (!EditPartMaker::ReadPart(Tables, FName(*Row), Loaded, Lines))
	{
		AddLog(FString::Printf(TEXT("ERROR: %s isn't in the table any more. Reload the tables."), *Row));
		return;
	}
	EditingRow = Row;
	Request = Loaded;
	ShowRequest();
	Saved = Request;
	AddLog(FString::Printf(TEXT("---- edit %s"), *Row));
	for (const FString& Line : Lines) AddLog(Line);
}

FText SEditPartMaker::GetStatusText() const
{
	if (!Tables.IsUsable())
	{
		return LOCTEXT("NoTables", "Tables not loaded - check Settings.");
	}
	return FText::FromString(FString::Printf(TEXT("Parts: %s (%d rows)    Unlock: %s (%d rows)    Mesh: %s"),
		*Tables.Parts->GetName(), Tables.Parts->GetRowMap().Num(), *Tables.Unlock->GetName(), Tables.Unlock->GetRowMap().Num(),
		Request.Mesh.IsValid() ? *Request.Mesh->GetName() : TEXT("(none)")));
}

TSharedRef<SWidget> SEditPartMaker::MakeRow(const FText& Label, TSharedRef<SWidget> Content, const FText& Tooltip)
{
	return AEWToolUI::MakeRow(Label, Content, Tooltip);
}

TSharedRef<SWidget> SEditPartMaker::MakeTextField(FString* Target, const FText& Hint)
{
	return AEWToolUI::MakeTextField(Target, Hint);
}

void SEditPartMaker::FillOptions(TArray<TSharedPtr<FString>>& Out, const TArray<FString>& Values, const TArray<FString>& Leading)
{
	Out.Reset();
	for (const FString& V : Leading) Out.Add(MakeShared<FString>(V));
	for (const FString& V : Values)
	{
		if (!Leading.Contains(V)) Out.Add(MakeShared<FString>(V));
	}
}

void SEditPartMaker::Select(const TSharedPtr<STextComboBox>& Combo, const TArray<TSharedPtr<FString>>& Options, const FString& Value, FString* Target)
{
	if (!Combo.IsValid())
	{
		return;
	}
	for (const TSharedPtr<FString>& Option : Options)
	{
		if (Option.IsValid() && *Option == Value)
		{
			Combo->SetSelectedItem(Option);
			*Target = Value;
			return;
		}
	}
	if (Options.Num() > 0)
	{
		Combo->SetSelectedItem(Options[0]);
		*Target = *Options[0];
	}
}

void SEditPartMaker::AddOption(const TSharedPtr<STextComboBox>& Combo, TArray<TSharedPtr<FString>>& Options, const FString& Value)
{
	if (Value.IsEmpty() || Options.ContainsByPredicate([&Value](const TSharedPtr<FString>& Option) { return *Option == Value; }))
	{
		return;
	}
	Options.Add(MakeShared<FString>(Value));
	if (Combo.IsValid())
	{
		Combo->RefreshOptions();
	}
}

void SEditPartMaker::ReloadTables()
{
	TArray<FString> Errors;
	Tables = EditPartMaker::LoadTables(Errors);
	LogText.Reset();
	for (const FString& E : Errors) AddLog(TEXT("ERROR: ") + E);

	FillOptions(SlotOptions, EditPartMaker::GetEnumOptions(Tables.Parts, TEXT("EditSlot")));
	FillOptions(GenderOptions, EditPartMaker::GetEnumOptions(Tables.Parts, TEXT("GenderCondition")));
	FillOptions(FaceOptions, EditPartMaker::GetEnumOptions(Tables.Parts, TEXT("FaceTypeCondition")));
	FillOptions(AttireOptions, EditPartMaker::GetEnumOptions(Tables.Parts, TEXT("AttireTypeCondition")));
	const TArray<FString> Categories = EditPartMaker::GetCategoryOptions(Tables.Category);
	FillOptions(WACategoryOptions, Categories, TArray<FString>{ FString(TEXT("None")) });
	FillOptions(CompatibleOptions, Categories, TArray<FString>{ FString(TEXT("---")) });

	for (TSharedPtr<STextComboBox> Combo : { SlotCombo, GenderCombo, FaceCombo, AttireCombo, WACategoryCombo, CompatibleCombo })
	{
		if (Combo.IsValid()) Combo->RefreshOptions();
	}
	if (IsEditing() && !(Tables.IsUsable() && Tables.Parts->GetRowMap().Contains(FName(*EditingRow))))
	{
		EditingRow.Reset();
		Request.bOverwrite = false;
	}
	if (IsEditing())
	{
		ShowRequest();
	}
	Select(SlotCombo, SlotOptions, Request.Slot.IsEmpty() ? FString(TEXT("Suits")) : Request.Slot, &Request.Slot);
	Select(GenderCombo, GenderOptions, Request.Gender.IsEmpty() ? FString(TEXT("Any")) : Request.Gender, &Request.Gender);
	Select(FaceCombo, FaceOptions, Request.FaceType.IsEmpty() ? FString(TEXT("Default")) : Request.FaceType, &Request.FaceType);
	Select(AttireCombo, AttireOptions, Request.Attire.IsEmpty() ? FString(TEXT("Any")) : Request.Attire, &Request.Attire);
	Select(WACategoryCombo, WACategoryOptions, Request.WACategory, &Request.WACategory);
	Select(CompatibleCombo, CompatibleOptions, Request.CompatibleCategory, &Request.CompatibleCategory);

	RefreshPartList();
	if (Tables.IsUsable())
	{
		AddLog(FString::Printf(TEXT("Tables loaded: %s (%d rows), %s (%d rows), %d categories."),
			*Tables.Parts->GetName(), Tables.Parts->GetRowMap().Num(), *Tables.Unlock->GetName(), Tables.Unlock->GetRowMap().Num(), Categories.Num()));
	}
}

void SEditPartMaker::SetMesh(USkeletalMesh* Mesh)
{
	if (!Mesh)
	{
		Request.Mesh.Reset();
		return;
	}
	if (IsEditing())
	{
		if (!ConfirmDiscard())
		{
			return;
		}
		StartNew();
	}
	EditPartMaker::FillDefaultsFromMesh(Mesh, Request);
	SuggestIds();
	AddLog(FString::Printf(TEXT("Mesh: %s"), *Mesh->GetPathName()));
}

void SEditPartMaker::OnSettingsChanged(UObject*, FPropertyChangedEvent&)
{
	ReloadTables();
}

void SEditPartMaker::OpenSettings()
{
	AEWToolUI::OpenSettings(GetDefault<UEditPartMakerSettings>()->GetSectionName());
}

void SEditPartMaker::SuggestIds(bool bPartsID, bool bUnlockID)
{
	if (!Tables.IsUsable())
	{
		return;
	}
	int32 PartsID = 0;
	int32 UnlockID = 0;
	EditPartMaker::SuggestIds(Tables, Request.bOverwrite ? Request.RowName : FString(), PartsID, UnlockID);
	if (bPartsID) Request.PartsID = PartsID;
	if (bUnlockID) Request.UnlockID = UnlockID;
	AddLog(FString::Printf(TEXT("Next free: PartsID %d, unlock ID %d"), Request.PartsID, Request.UnlockID));
}

void SEditPartMaker::UseContentBrowserSelection()
{
	FContentBrowserModule& ContentBrowser = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
	TArray<FAssetData> Selected;
	ContentBrowser.Get().GetSelectedAssets(Selected);
	for (const FAssetData& Asset : Selected)
	{
		if (USkeletalMesh* Mesh = Cast<USkeletalMesh>(Asset.GetAsset()))
		{
			SetMesh(Mesh);
			return;
		}
	}
	AddLog(TEXT("No skeletal mesh selected in the Content Browser."));
}

void SEditPartMaker::DeleteSelected()
{
	TArray<FName> Rows;
	for (const TSharedPtr<FEditPartListItem>& Item : ListView->GetSelectedItems())
	{
		Rows.Add(FName(*Item->Row));
	}
	FPartDeletePlan Plan;
	EditPartMaker::PlanDelete(Tables, Rows, Plan);
	if (Plan.Protected.Num() > 0)
	{
		AddLog(FString::Printf(TEXT("Not deleted, part of Essentials: %s"), *FString::Join(Plan.Protected, TEXT(", "))));
	}
	if (Plan.Rows.Num() == 0)
	{
		return;
	}

	TArray<FString> Names;
	for (int32 Index = 0; Index < Plan.Rows.Num() && Index < 15; ++Index)
	{
		Names.Add(Plan.Rows[Index].ToString());
	}
	FString Message = FString::Printf(TEXT("Delete %d part(s)?\n\n%s%s\n\nRows: %d in %s, %d in %s\nAssets: %d"),
		Plan.Rows.Num(), *FString::Join(Names, TEXT(", ")), Plan.Rows.Num() > Names.Num() ? TEXT(", ...") : TEXT(""),
		Plan.Rows.Num(), *Tables.Parts->GetName(), Plan.UnlockRows.Num(), *Tables.Unlock->GetName(), Plan.Packages.Num());
	if (Plan.Folders.Num() > 0)
	{
		Message += TEXT("\n\nThese folders go with everything in them:");
		for (int32 Index = 0; Index < Plan.Folders.Num() && Index < 10; ++Index)
		{
			Message += TEXT("\n") + Plan.Folders[Index];
		}
		if (Plan.Folders.Num() > 10)
		{
			Message += FString::Printf(TEXT("\nand %d more"), Plan.Folders.Num() - 10);
		}
	}
	if (Plan.Kept.Num() > 0)
	{
		Message += TEXT("\n\nNot imported here, so only the parts asset and its label go; the model stays:\n") + FString::Join(Plan.Kept, TEXT("\n"));
	}
	Message += TEXT("\n\nThis can't be undone.");
	if (FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, FText::FromString(Message)) != EAppReturnType::Yes)
	{
		return;
	}

	AddLog(TEXT("---- delete"));
	if (Request.Mesh.IsValid() && Plan.Packages.Contains(Request.Mesh->GetOutermost()->GetName()))
	{
		Request.Mesh.Reset();
	}
	if (Plan.Packages.Contains(FPackageName::ObjectPathToPackageName(Request.ThumbnailPath)))
	{
		Request.ThumbnailPath = GetDefault<UEditPartMakerSettings>()->DefaultThumbnail.ToString();
	}
	TArray<FString> Lines;
	const bool bOk = EditPartMaker::DeleteParts(Tables, Plan, Lines);
	for (const FString& Line : Lines) AddLog(Line);
	AddLog(bOk ? TEXT("Done.") : TEXT("Failed - see the errors above."));
	if (bOk && IsEditing() && Plan.Rows.Contains(FName(*EditingRow)))
	{
		StartNew();
	}
	else if (Plan.Rows.Contains(FName(*Request.RowName)))
	{
		Request.bOverwrite = IsEditing();
	}
	RefreshPartList();
}

void SEditPartMaker::ShowRequest()
{
	if (IsEditing())
	{
		AddOption(SlotCombo, SlotOptions, Request.Slot);
		AddOption(GenderCombo, GenderOptions, Request.Gender);
		AddOption(FaceCombo, FaceOptions, Request.FaceType);
		AddOption(AttireCombo, AttireOptions, Request.Attire);
		AddOption(WACategoryCombo, WACategoryOptions, Request.WACategory);
		AddOption(CompatibleCombo, CompatibleOptions, Request.CompatibleCategory);
	}
	Select(SlotCombo, SlotOptions, Request.Slot, &Request.Slot);
	Select(GenderCombo, GenderOptions, Request.Gender, &Request.Gender);
	Select(FaceCombo, FaceOptions, Request.FaceType, &Request.FaceType);
	Select(AttireCombo, AttireOptions, Request.Attire, &Request.Attire);
	Select(WACategoryCombo, WACategoryOptions, Request.WACategory, &Request.WACategory);
	Select(CompatibleCombo, CompatibleOptions, Request.CompatibleCategory, &Request.CompatibleCategory);
}

void SEditPartMaker::ImportOldMods()
{
	if (!ConfirmDiscard())
	{
		return;
	}
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	TArray<FString> Files;
	if (!Desktop || !Desktop->OpenFileDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared()),
		LOCTEXT("PickOldMods", "Pick old mods").ToString(), FEditorDirectories::Get().GetLastDirectory(ELastDirectory::GENERIC_IMPORT), FString(),
		TEXT("Packed mods (*.utoc)|*.utoc"), EFileDialogFlags::Multiple, Files) || Files.Num() == 0)
	{
		return;
	}
	FEditorDirectories::Get().SetLastDirectory(ELastDirectory::GENERIC_IMPORT, FPaths::GetPath(Files[0]));

	const int32 Chunk = IsEditing() ? 0 : Request.ChunkID;
	StartNew();
	const bool bMakeParts = Files.Num() > 1;
	TArray<FString> Failed;
	FScopedSlowTask Progress(Files.Num(), LOCTEXT("ImportingMods", "Importing old mods..."));
	Progress.MakeDialog(true);
	for (const FString& File : Files)
	{
		if (Progress.ShouldCancel())
		{
			AddLog(TEXT("Stopped."));
			break;
		}
		Progress.EnterProgressFrame(1.f, FText::FromString(FPaths::GetBaseFilename(File)));
		AddLog(TEXT("---- import ") + FPaths::GetCleanFilename(File));
		TArray<FString> Lines;
		OldModImporter::FResult Result;
		bool bOk = OldModImporter::Import(File, Result, Lines);
		if (bOk)
		{
			OldModImporter::FillRequest(Tables, Result, Request, Lines);
			Request.ChunkID = Chunk;
			ShowRequest();
			if (bMakeParts)
			{
				bOk = EditPartMaker::MakePart(Tables, Request, Lines);
				OldModImporter::Unload(Result);
			}
		}
		for (const FString& Line : Lines) AddLog(Line);
		if (!bOk)
		{
			Failed.Add(FPaths::GetBaseFilename(File));
		}
	}
	if (bMakeParts)
	{
		StartNew();
	}
	RefreshPartList();
	if (bMakeParts)
	{
		AddLog(Failed.Num() == 0 ? FString(TEXT("Done.")) : FString::Printf(TEXT("Not made: %s - see the errors above."), *FString::Join(Failed, TEXT(", "))));
	}
	else if (Failed.Num() == 0)
	{
		AddLog(TEXT("Imported. Check the fields, then Make part."));
	}
}

void SEditPartMaker::ImportNewModel()
{
	if (!ConfirmDiscard())
	{
		return;
	}
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	TArray<FString> Files;
	if (!Desktop || !Desktop->OpenFileDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared()),
		LOCTEXT("PickNewModel", "Pick a rigged model").ToString(), FEditorDirectories::Get().GetLastDirectory(ELastDirectory::FBX), FString(),
		TEXT("Rigged model (*.fbx)|*.fbx"), EFileDialogFlags::None, Files) || Files.Num() == 0)
	{
		return;
	}
	FEditorDirectories::Get().SetLastDirectory(ELastDirectory::FBX, FPaths::GetPath(Files[0]));

	const int32 Chunk = IsEditing() ? 0 : Request.ChunkID;
	StartNew();
	AddLog(TEXT("---- import ") + FPaths::GetCleanFilename(Files[0]));
	TArray<FString> Lines;
	NewModelImporter::FResult Result;
	const bool bOk = NewModelImporter::Import(Files[0], Result, Lines);
	if (bOk)
	{
		NewModelImporter::FillRequest(Tables, Result, Request, Lines);
		Request.ChunkID = Chunk;
		ShowRequest();
	}
	for (const FString& Line : Lines) AddLog(Line);
	AddLog(bOk ? TEXT("Imported. Check the fields, then Make part.") : TEXT("Not imported - see the errors above."));
}

void SEditPartMaker::CheckOnly()
{
	TArray<FString> Errors;
	TArray<FString> Warnings;
	EditPartMaker::Validate(Tables, Request, Errors, Warnings);
	AddLog(TEXT("---- check"));
	for (const FString& E : Errors) AddLog(TEXT("ERROR: ") + E);
	for (const FString& W : Warnings) AddLog(TEXT("warning: ") + W);
	if (Errors.Num() == 0) AddLog(IsEditing() ? TEXT("OK - ready to save.") : TEXT("OK - ready to make."));
}

void SEditPartMaker::DoMake()
{
	AddLog((IsEditing() ? TEXT("---- save ") : TEXT("---- make ")) + Request.RowName);
	TArray<FString> Log;
	const bool bOk = EditPartMaker::MakePart(Tables, Request, Log);
	for (const FString& Line : Log) AddLog(Line);
	AddLog(bOk ? TEXT("Done.") : TEXT("Failed - see errors above."));
	if (bOk)
	{
		Request.bOverwrite = true;
		Request.ChunkID = 0;
		EditingRow = Request.RowName;
		Saved = Request;
		RefreshPartList();
	}
}

void SEditPartMaker::AddLog(const FString& Line)
{
	UE_LOG(LogAEWEditPartMaker, Log, TEXT("%s"), *Line);
	LogText += Line + TEXT("\n");
}

#undef LOCTEXT_NAMESPACE
