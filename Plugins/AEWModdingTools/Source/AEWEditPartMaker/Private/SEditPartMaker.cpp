#include "SEditPartMaker.h"
#include "EditPartMakerSettings.h"
#include "SkinHairMatch.h"
#include "OldModImporter.h"
#include "NewModelImporter.h"

#include "AssetThumbnail.h"
#include "DesktopPlatformModule.h"
#include "EditorDirectories.h"
#include "EditorStyleSet.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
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
#include "AEWMadeList.h"
#include "AEWToolUI.h"
#include "AEWTableUtils.h"

#define LOCTEXT_NAMESPACE "AEWEditPartMaker"

void SEditPartMaker::Construct(const FArguments& InArgs)
{
	ThumbnailPool = MakeShareable(new FAssetThumbnailPool(16));
	Request.ThumbnailPath = GetDefault<UEditPartMakerSettings>()->DefaultThumbnail.ToString();
	Request.CompatibleCategory = TEXT("---");
	Request.WACategory = TEXT("None");

	TArray<FName> AssetClasses = { USkeletalMesh::StaticClass()->GetFName() };
	const FName PartsAsset = EditPartMaker::PartsAssetClass();
	if (!PartsAsset.IsNone())
	{
		AssetClasses.Add(PartsAsset);
	}

	FToolWindow Window;
	Window.Files = {
		AEWToolUI::MakeButton(LOCTEXT("NewPart", "New"), LOCTEXT("NewPartTip", "Start another part."), [this]() { if (ConfirmDiscard()) StartNew(); }),
		AEWToolUI::MakeAssetButton(LOCTEXT("Edit", "Edit..."), LOCTEXT("EditTip", "Pick a mesh or parts asset. A mesh without a part starts a new one."), AssetClasses, nullptr,
			[this](const FAssetData& Asset) { EditAsset(Asset); }),
		AEWToolUI::MakeButton(LOCTEXT("ImportNew", "Import model..."),
			LOCTEXT("ImportNewTip", "Import a model rigged on the AEW skeleton (.fbx). Textures go in a textures folder next to it, named <slot>_color, _nrm and _orm."),
			[this]() { ImportNewModel(); }, TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return Tables.IsUsable(); }))),
		AEWToolUI::MakeButton(LOCTEXT("ImportOld", "Import old mod..."),
			LOCTEXT("ImportOldTip", "Import packed mods that replaced a game part (.utoc). Several at once are made into parts right away."),
			[this]() { ImportOldMods(); }, TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return Tables.IsUsable(); }))) };
	Window.Actions = {
		AEWToolUI::MakeOrSaveButton(LOCTEXT("MakePartButton", "Make part"), [this]() { return IsEditing(); },
			[this]() { return Tables.IsUsable() && Request.Mesh.IsValid() && (!IsEditing() || !Request.SameAs(Saved)); }, [this]() { DoMake(); }),
		AEWToolUI::MakeButton(LOCTEXT("MatchLook", "Match game look"),
			LOCTEXT("MatchLookTip", "Set skin and hair shine of the selected parts to what the game's wrestlers have. Replaces your own RoughnessMin, RoughnessMax and Tint_Color."),
			[this]() { MatchSelected(); }, TAttribute<bool>::Create([this]() { return Tables.IsUsable() && List->GetSelected().Num() > 0; })),
		AEWToolUI::MakeDangerButton(LOCTEXT("DeletePart", "Delete..."), LOCTEXT("DeletePartTip", "Delete the selected parts with their rows, unlocks and assets."),
			[this]() { DeleteSelected(); }, TAttribute<bool>::Create([this]() { return Tables.IsUsable() && List->GetSelected().Num() > 0; })) };
	Window.Maintenance = {
		AEWToolUI::MakeButton(LOCTEXT("Reload", "Reload tables"), LOCTEXT("ReloadTip", "Read the tables again."), [this]() { ReloadTables(); }) };
	Window.Status = TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SEditPartMaker::GetStatusText));
	Window.List = SAssignNew(List, SMadeList)
		.Columns({ LOCTEXT("ColId", "ID"), LOCTEXT("ColName", "Name"), LOCTEXT("ColSlot", "Slot"), LOCTEXT("ColRow", "Row") })
		.MultiSelect(true)
		.OnPicked([this](const FString& Row) { OnPartPicked(Row); });
	Window.Main = {
		AEWToolUI::MakeSection(LOCTEXT("RowSection", "Part"), AEWToolUI::MakeFields({
			AEWToolUI::MakeRow(LOCTEXT("Mesh", "Skeletal mesh"),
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
				.DisplayThumbnail(true)),
			AEWToolUI::MakeRow(LOCTEXT("Label", "Menu label"), AEWToolUI::MakeTextField(&Request.Label), LOCTEXT("LabelTip", "Name in the create-a-wrestler menu.")),
			AEWToolUI::MakeRow(LOCTEXT("Slot", "Edit slot"), SAssignNew(SlotCombo, STextComboBox).OptionsSource(&SlotOptions)
				.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type) { if (V.IsValid()) Request.Slot = *V; })),
			AEWToolUI::MakeRow(LOCTEXT("Gender", "Gender"), SAssignNew(GenderCombo, STextComboBox).OptionsSource(&GenderOptions)
				.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type) { if (V.IsValid()) Request.Gender = *V; })),
			AEWToolUI::MakeRow(LOCTEXT("WACat", "Category"), SAssignNew(WACategoryCombo, STextComboBox).OptionsSource(&WACategoryOptions)
				.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type) { if (V.IsValid()) Request.WACategory = *V; }),
				LOCTEXT("WACatTip", "Which body sections it hides. None for heads.")),
			AEWToolUI::MakeRow(LOCTEXT("Thumb", "Thumbnail"),
				SNew(SObjectPropertyEntryBox)
				.AllowedClass(UTexture2D::StaticClass())
				.ObjectPath_Lambda([this]() { return Request.ThumbnailPath; })
				.OnObjectChanged_Lambda([this](const FAssetData& Asset) { Request.ThumbnailPath = Asset.IsValid() ? Asset.ObjectPath.ToString() : FString(); })
				.ThumbnailPool(ThumbnailPool)
				.AllowClear(true)) })) };
	Window.Advanced = AEWToolUI::MakeFields({
			AEWToolUI::MakeRow(LOCTEXT("RowName", "Row name"),
				AEWToolUI::EnableIf([this]() { return !IsEditing(); }, AEWToolUI::MakeTextField(&Request.RowName)),
				LOCTEXT("RowNameTip", "No spaces. Fixed once the part is made.")),
			AEWToolUI::MakeRow(LOCTEXT("WAName", "Parts asset"),
				AEWToolUI::EnableIf([this]() { return !IsEditing(); }, AEWToolUI::MakeTextField(&Request.WAName)),
				LOCTEXT("WANameTip", "Asset name, starts with WA_.")),
			AEWToolUI::MakeRow(LOCTEXT("Face", "Face type"), SAssignNew(FaceCombo, STextComboBox).OptionsSource(&FaceOptions)
				.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type) { if (V.IsValid()) Request.FaceType = *V; }),
				LOCTEXT("FaceTip", "One per head.")),
			AEWToolUI::MakeRow(LOCTEXT("Attire", "Attire"), SAssignNew(AttireCombo, STextComboBox).OptionsSource(&AttireOptions)
				.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type) { if (V.IsValid()) Request.Attire = *V; })),
			AEWToolUI::MakeRow(LOCTEXT("CompatCat", "Compatible"), SAssignNew(CompatibleCombo, STextComboBox).OptionsSource(&CompatibleOptions)
				.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type) { if (V.IsValid()) Request.CompatibleCategory = *V; }),
				LOCTEXT("CompatTip", "Usually ---.")),
			AEWToolUI::MakeRow(LOCTEXT("PartsId", "Parts ID"),
				AEWToolUI::MakeIdField(&Request.PartsID, [this]() { SuggestIds(true, false); }),
				LOCTEXT("PartsIdTip", "Unique. Saved wrestlers find their parts by it.")),
			AEWToolUI::MakeRow(LOCTEXT("UnlockId", "Unlock ID"),
				AEWToolUI::MakeIdField(&Request.UnlockID, [this]() { SuggestIds(false, true); }),
				LOCTEXT("UnlockIdTip", "Each part needs its own.")),
			AEWToolUI::ShowIf([this]() { return !IsEditing(); }, AEWToolUI::MakeRow(LOCTEXT("Overwrite", "Update existing"), AEWToolUI::MakeCheck(&Request.bOverwrite), LOCTEXT("OverwriteTip", "Replace a part with the same row name."))) });
	Window.Packaging = AEWToolUI::MakePackagingSection(&Request.ChunkID, [this]() { return EditPartMaker::LabelFor(Tables, Request); });
	Window.Settings = GetMutableDefault<UEditPartMakerSettings>();
	Window.Log = &LogText;
	ChildSlot[ AEWToolUI::MakeToolWindow(Window) ];

	GetMutableDefault<UEditPartMakerSettings>()->OnSettingChanged().AddSP(this, &SEditPartMaker::OnSettingsChanged);
	ReloadTables();
	Saved = Request;
	AddLog(TEXT("Pick a skeletal mesh, check the fields, then Make part. To change one, click it in the list."));
}

void SEditPartMaker::RefreshPartList()
{
	TArray<FMadeItem> Items;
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
			const FString Package = EditPartMaker::GetPartPackage(Tables, Pair.Key);
			const bool bMissing = Package.IsEmpty() || !FPackageName::DoesPackageExist(Package);
			Items.Add({ Pair.Key.ToString(), { Read(Pair.Value, TEXT("PartsID")), Read(Pair.Value, TEXT("Label")) + (bMissing ? TEXT(" (files missing)") : TEXT("")),
				Read(Pair.Value, TEXT("EditSlot")), Pair.Key.ToString() } });
		}
	}
	List->SetItems(Items);
	if (IsEditing())
	{
		List->Select(EditingRow);
	}
}

void SEditPartMaker::OnPartPicked(const FString& Row)
{
	if (Row == EditingRow)
	{
		return;
	}
	if (ConfirmDiscard())
	{
		EditRow(Row);
	}
	else
	{
		List->Select(EditingRow);
	}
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
	List->Select(FString());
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
	return IsEditing() ? FText::FromString(TEXT("Editing part ") + EditingRow) : LOCTEXT("StatusNew", "New part");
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

void SEditPartMaker::EditAsset(const FAssetData& Asset)
{
	const FName Row = EditPartMaker::FindPart(Tables, Asset.PackageName);
	if (!Row.IsNone())
	{
		if (EditingRow != Row.ToString() && ConfirmDiscard())
		{
			EditRow(Row.ToString());
			List->Select(EditingRow);
		}
		return;
	}
	if (USkeletalMesh* Mesh = Cast<USkeletalMesh>(Asset.GetAsset()))
	{
		SetMesh(Mesh);
		return;
	}
	AddLog(FString::Printf(TEXT("%s isn't used by a part you made."), *Asset.AssetName.ToString()));
}

void SEditPartMaker::DeleteSelected()
{
	TArray<FName> Rows;
	for (const FString& Row : List->GetSelected())
	{
		Rows.Add(FName(*Row));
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

void SEditPartMaker::MatchSelected()
{
	AddLog(TEXT("---- match game look"));
	const TArray<FString> Rows = List->GetSelected();
	FScopedSlowTask Progress(Rows.Num(), LOCTEXT("MatchingLook", "Matching skin and hair..."));
	Progress.MakeDialog();
	TArray<UPackage*> Packages;
	TArray<FString> Lines;
	for (const FString& Row : Rows)
	{
		Progress.EnterProgressFrame(1.f, FText::FromString(Row));
		FPartRequest Part;
		TArray<FString> PartLines;
		if (!EditPartMaker::ReadPart(Tables, FName(*Row), Part, PartLines) || !Part.Mesh.IsValid())
		{
			Lines.Add(FString::Printf(TEXT("ERROR: the model of %s wasn't found."), *Row));
			continue;
		}
		SkinHairMatch::Match(Part.Mesh.Get(), Packages, Lines);
	}
	if (Packages.Num() > 0)
	{
		FEditorFileUtils::PromptForCheckoutAndSave(Packages, false, false);
		Lines.Add(TEXT("Saved. Package the mod to see it in the game."));
	}
	for (const FString& Line : Lines) AddLog(Line);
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
