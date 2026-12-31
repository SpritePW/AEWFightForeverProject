#include "SAnimImporter.h"
#include "SMovePreview.h"
#include "AnimImporterSettings.h"
#include "AEWDelete.h"
#include "AEWMadeList.h"
#include "AEWToolUI.h"
#include "MoveMaker.h"

#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequenceBase.h"
#include "AssetData.h"
#include "AssetThumbnail.h"
#include "ContentBrowserModule.h"
#include "DesktopPlatformModule.h"
#include "EditorDirectories.h"
#include "AssetRegistryModule.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "IContentBrowserSingleton.h"
#include "IDesktopPlatform.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PropertyCustomizationHelpers.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "AEWAnimImporter"

void SAnimImporter::Construct(const FArguments& InArgs)
{
	ThumbnailPool = MakeShareable(new FAssetThumbnailPool(8));

	FToolWindow Window;
	Window.Files = {
		AEWToolUI::MakeButton(LOCTEXT("New", "New"), LOCTEXT("NewTip", "Start another move."), [this]() { StartNew(); }),
		AEWToolUI::MakeAssetButton(LOCTEXT("Edit", "Edit..."), LOCTEXT("EditTip", "Pick a montage you made."), { TEXT("AnimMontage") },
			[](const FAssetData& Asset) { return AnimImporter::IsMade(Asset); },
			[this](const FAssetData& Asset) { EditAsset(Asset); }) };
	Window.Actions = {
		AEWToolUI::ShowIf([this]() { return IsEditing() || Request.bAddMove; },
			AEWToolUI::MakeOrSaveButton(LOCTEXT("Make", "Make move"), [this]() { return IsEditing(); },
				[this]() { return IsEditing() || (Request.MoveTemplate > 0 && MissingParts().Num() == 0); }, [this]() { IsEditing() ? SaveEdit() : MakeNew(); })),
		AEWToolUI::ShowIf([this]() { return !IsEditing() && !Request.bAddMove; },
			AEWToolUI::MakePrimaryButton(LOCTEXT("MakeAnimations", "Make animations"), LOCTEXT("MakeAnimationsTip", "Import without adding a move."), [this]() { MakeNew(); },
				TAttribute<bool>::Create([this]() { return Files.Num() > 0; }))),
		AEWToolUI::ShowIf([this]() { return IsEditing(); },
			AEWToolUI::MakeDangerButton(LOCTEXT("DeleteMove", "Delete..."), LOCTEXT("DeleteMoveTip", "Delete this move with its rows, unlock and animations."),
				[this]() { DeleteEdited(); })) };
	Window.Maintenance = {
		AEWToolUI::MakeButton(LOCTEXT("Reload", "Reload tables"), LOCTEXT("ReloadTip", "Read the tables again."), [this]() { ReadSounds(); RefreshList(); }) };
	Window.Status = TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SAnimImporter::GetStatusText));
	SAssignNew(Preview, SMovePreview, &Request);
	Window.List = SNew(SSplitter)
		.Orientation(Orient_Vertical)
		+ SSplitter::Slot().Value(0.7f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.f)
			[
				Preview.ToSharedRef()
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
			[
				Preview->MakeTimeline([this]() { SoundHere(); })
			]
		]
		+ SSplitter::Slot().Value(0.3f)
		[
			SAssignNew(List, SMadeList)
			.Columns({ LOCTEXT("ColId", "ID"), LOCTEXT("ColName", "Name"), LOCTEXT("ColType", "Type"), LOCTEXT("ColSet", "Set") })
			.OnPicked([this](const FString& Key) { EditAsset(AEWToolUI::FindAsset(Key)); })
		];
	Window.Main = {
		AEWToolUI::MakeSection(LOCTEXT("MoveSection", "Move"), AEWToolUI::MakeFields({
			AEWToolUI::MakeRow(LOCTEXT("Set", "Set name"), AEWToolUI::EnableIf([this]() { return !IsEditing(); }, AEWToolUI::MakeTextField(&Request.SetName)), LOCTEXT("SetTip", "Folder and start of the asset names.")),
			AEWToolUI::ShowIf([this]() { return !IsEditing(); }, AEWToolUI::MakeRow(LOCTEXT("AddMove", "Add as a move"), AEWToolUI::MakeCheck(&Request.bAddMove), LOCTEXT("AddMoveTip", "Add it to the move tables."))),
			AEWToolUI::ShowIf([this]() { return Request.bAddMove; }, AEWToolUI::MakeRow(LOCTEXT("MoveName", "Move name"), AEWToolUI::MakeTextField(&Request.MoveName), LOCTEXT("MoveNameTip", "Name in the game. Saved in capitals."))),
			AEWToolUI::ShowIf([this]() { return Request.bAddMove && (!IsEditing() || Edit.Before.MoveTemplate <= 0); }, AEWToolUI::MakeRow(LOCTEXT("Type", "Move type"), MakeTypePicker(), LOCTEXT("TypeTip", "When it is used, and its menu."))),
			AEWToolUI::ShowIf([this]() { return Request.bAddMove && (!IsEditing() || Edit.Before.MoveTemplate <= 0); }, AEWToolUI::MakeRow(LOCTEXT("Ending", "Opponent ends"), MakeEndingPicker(), LOCTEXT("EndingTip", "How your animation leaves him."))),
			AEWToolUI::ShowIf([this]() { return Request.bAddMove && (!IsEditing() || Edit.Before.MoveTemplate <= 0); }, AEWToolUI::MakeRow(LOCTEXT("Template", "Works like"), MakeTemplatePicker(), LOCTEXT("TemplateTip", "Events, damage and reversal come from this move."))),
			AEWToolUI::MakeRow(LOCTEXT("Speed", "Play speed"), AEWToolUI::MakeFloat(&Request.PlayRate), LOCTEXT("SpeedTip", "1 = speed of the file.")),
			AEWToolUI::MakeRow(LOCTEXT("HitFrame", "Hit frame"), MakeFrame(&Request.Hit.Frame, -1), LOCTEXT("HitFrameTip", "Frame where the hit lands.")),
			AEWToolUI::ShowIf([this]() { return Request.bAddMove; }, AEWToolUI::MakeRow(LOCTEXT("ReversalHit", "Reversal hit frame"), MakeFrame(&Request.ReversalHitFrame, -1), LOCTEXT("ReversalHitTip", "Only for your own reversal."))) })),
		AEWToolUI::MakeSection(LOCTEXT("FilesSection", "Animations"), AEWToolUI::MakeFields({
			AEWToolUI::ShowIf([this]() { return Request.bAddMove; }, AEWToolUI::MakeFields({
				MakePart(EMoveRole::Attacker, LOCTEXT("Attacker", "Wrestler")),
				MakePart(EMoveRole::Opponent, LOCTEXT("Opponent", "Opponent")),
				MakePart(EMoveRole::Partner, LOCTEXT("Partner", "Partner")),
				AEWToolUI::ShowIf([this]() { return IsPartShown(EMoveRole::ConnectAttacker); }, SNew(STextBlock).ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Text(LOCTEXT("ConnectTitle", "When the strike connects (optional)"))),
				MakePart(EMoveRole::ConnectAttacker, LOCTEXT("ConnectAttacker", "Wrestler")),
				MakePart(EMoveRole::ConnectOpponent, LOCTEXT("ConnectOpponent", "Opponent")),
				AEWToolUI::ShowIf([this]() { return IsPartShown(EMoveRole::ReversalAttacker); }, SNew(STextBlock).ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Text(LOCTEXT("ReversalTitle", "Own reversal (optional)"))),
				MakePart(EMoveRole::ReversalAttacker, LOCTEXT("ReversalAttacker", "Wrestler")),
				MakePart(EMoveRole::ReversalOpponent, LOCTEXT("ReversalOpponent", "Opponent")),
				MakePart(EMoveRole::ReversalPartner, LOCTEXT("ReversalPartner", "Partner")) })),
			AEWToolUI::ShowIf([this]() { return !Request.bAddMove; }, SNew(STextBlock).AutoWrapText(true).Text(this, &SAnimImporter::GetFilesText)),
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 4, 4, 0)
			[
				AEWToolUI::MakeButton(LOCTEXT("AddFiles", "Add several..."), LOCTEXT("AddFilesTip", "Fills the slots by the end of the file names: _A, _B, _C, _RevA, _HitA..."), [this]() { AddFiles(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 4, 0, 0)
			[
				AEWToolUI::MakeButton(LOCTEXT("ClearFiles", "Clear"), LOCTEXT("ClearFilesTip", "Forget the picked files."),
					[this]() { Files.Reset(); for (FString& File : Request.PartFiles) { File.Reset(); } }, TAttribute<bool>::Create([this]() { return Files.Num() > 0 || HasParts(); }))
			],
			AEWToolUI::ShowIf([this]() { return Request.bAddMove && !IsEditing() && MissingParts().Num() > 0; },
				SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground()).Text(this, &SAnimImporter::GetMissingText)) })),
		AEWToolUI::MakeSection(LOCTEXT("SoundsSection", "Sounds"), AEWToolUI::MakeFields({
			AEWToolUI::ShowIf([this]() { return !IsEditing() && Request.bAddMove; },
				AEWToolUI::MakeRow(LOCTEXT("CopySounds", "Copy sounds"), AEWToolUI::MakeCheck(&Request.bCopySounds), LOCTEXT("CopySoundsTip", "Those of the move it works like. They are in the list once the move is made."))),
			SAssignNew(SoundBox, SVerticalBox),
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 4, 4, 0)
			[
				AEWToolUI::MakeButton(LOCTEXT("AddSound", "Add sound"), LOCTEXT("AddSoundTip", "One more line."), [this]()
				{
					FMoveSound Sound;
					if (Request.Sounds.Num() > 0)
					{
						Sound = Request.Sounds.Last();
						Sound.Sound.Reset();
					}
					Request.Sounds.Add(Sound);
					RebuildSounds();
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 4, 4, 0)
			[
				AEWToolUI::ShowIf([this]() { return IsEditing() && Request.MoveTemplate > 0; },
					AEWToolUI::MakeButton(LOCTEXT("CopyAgain", "Copy from Works like"), LOCTEXT("CopyAgainTip", "Replaces the list with the sounds of the copied move."), [this]()
					{
						Request.Sounds = AnimImporter::CopiedSounds(Edit, Request);
						RebuildSounds();
					}))
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 4, 0, 0)
			[
				AEWToolUI::MakeButton(LOCTEXT("ClearSounds", "Clear"), LOCTEXT("ClearSoundsTip", "Empties the list."), [this]() { Request.Sounds.Reset(); RebuildSounds(); },
					TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return Request.Sounds.Num() > 0; })))
			] })) };
	Window.Advanced = AEWToolUI::MakeFields({
			AEWToolUI::ShowIf([this]() { return !IsPair(); }, AEWToolUI::MakeRow(LOCTEXT("HitSound", "Hit sound"), MakeSound(&Request.Hit), LOCTEXT("HitSoundTip", "Plays when the hit connects."))),
			AEWToolUI::MakeRow(LOCTEXT("RootMotion", "Root motion"), AEWToolUI::MakeCheck(&Request.bRootMotion), LOCTEXT("RootMotionTip", "The Root bone moves the wrestler.")),
			AEWToolUI::MakeRow(LOCTEXT("Loop", "Loop"), AEWToolUI::MakeCheck(&Request.bLoop), LOCTEXT("LoopTip", "Repeat until something else plays.")),
			AEWToolUI::MakeRow(LOCTEXT("BlendIn", "Blend in"), AEWToolUI::MakeFloat(&Request.BlendIn), LOCTEXT("BlendInTip", "Seconds.")),
			AEWToolUI::MakeRow(LOCTEXT("BlendOut", "Blend out"), AEWToolUI::MakeFloat(&Request.BlendOut), LOCTEXT("BlendOutTip", "Seconds.")),
			AEWToolUI::ShowIf([this]() { return !IsEditing(); }, AEWToolUI::MakeRow(LOCTEXT("Asset", "Asset name"), AEWToolUI::MakeTextField(&Request.AssetName), LOCTEXT("AssetTip", "Used instead of the file name."))),
			AEWToolUI::ShowIf([this]() { return Request.bAddMove; }, AEWToolUI::MakeRow(LOCTEXT("MoveId", "Move ID"),
				AEWToolUI::EnableIf([this]() { return !IsEditing(); }, AEWToolUI::MakeIdField(&Request.MoveId, [this]() { SuggestIds(true, false); })),
				LOCTEXT("MoveIdTip", "Row in the move tables."))),
			AEWToolUI::ShowIf([this]() { return Request.bAddMove; }, AEWToolUI::MakeRow(LOCTEXT("UnlockId", "Unlock ID"),
				AEWToolUI::EnableIf([this]() { return !IsEditing(); }, AEWToolUI::MakeIdField(&Request.UnlockId, [this]() { SuggestIds(false, true); })),
				LOCTEXT("UnlockIdTip", "Each move needs its own."))),
			AEWToolUI::ShowIf([this]() { return !IsEditing(); }, AEWToolUI::MakeRow(LOCTEXT("Fps", "Frames/second"), AEWToolUI::MakeNumber(&Request.Fps, 1), LOCTEXT("FpsTip", "Frame rate of the import."))),
			AEWToolUI::ShowIf([this]() { return !IsEditing(); }, AEWToolUI::MakeRow(LOCTEXT("Notifies", "Events from"),
				SNew(SObjectPropertyEntryBox)
				.AllowedClass(UAnimSequenceBase::StaticClass())
				.ObjectPath_Lambda([this]() { return Request.NotifySource; })
				.OnObjectChanged_Lambda([this](const FAssetData& Asset) { Request.NotifySource = Asset.IsValid() ? Asset.ObjectPath.ToString() : FString(); })
				.ThumbnailPool(ThumbnailPool)
				.AllowClear(true),
				LOCTEXT("NotifiesTip", "Copy the events of this montage."))),
			AEWToolUI::ShowIf([this]() { return !IsEditing(); }, AEWToolUI::MakeRow(LOCTEXT("Overwrite", "Update existing"), AEWToolUI::MakeCheck(&Request.bOverwrite), LOCTEXT("OverwriteTip", "Replace assets with the same name."))) });
	Window.Packaging = AEWToolUI::MakePackagingSection(&Request.ChunkID, [this]() { return AnimImporter::LabelFor(Request); });
	Window.Settings = GetMutableDefault<UAnimImporterSettings>();
	Window.Log = &LogText;
	Request.bAddMove = true;
	ChildSlot[ AEWToolUI::MakeToolWindow(Window) ];
	GetMutableDefault<UAnimImporterSettings>()->OnSettingChanged().AddSP(this, &SAnimImporter::OnSettingsChanged);
	ReadSounds();
	RefreshList();
	SuggestIds();

	AddLog(TEXT("Set the fields, pick the animations, then Make move. To change one, click it in the list."));
}

void SAnimImporter::ShowPreview()
{
	const UAnimImporterSettings* Settings = GetDefault<UAnimImporterSettings>();
	FString Problem;
	USkeletalMesh* Model = SAEWPreview::FindModel(Settings->PreviewModel, Settings->Skeleton, Problem);
	USkeletalMesh* Opponent = SAEWPreview::FindModel(Settings->PreviewOpponent, Settings->Skeleton, Problem);
	if (!Problem.IsEmpty())
	{
		AddLog(Problem);
	}
	Preview->SetMove(&Edit, Model, Opponent);
}

void SAnimImporter::OnSettingsChanged(UObject*, FPropertyChangedEvent&)
{
	if (IsEditing())
	{
		ShowPreview();
	}
}

void SAnimImporter::SoundHere()
{
	FMoveSound Sound;
	Sound.Role = Preview->GetFirstRole();
	Sound.Frame = Preview->GetFrame();
	Request.Sounds.Add(Sound);
	RebuildSounds();
}

void SAnimImporter::StartNew()
{
	Preview->SetMove(nullptr, nullptr, nullptr);
	const FString Set = Request.SetName;
	Request = FAnimImportRequest();
	Request.SetName = Set;
	Request.bAddMove = true;
	Edit = FAnimEdit();
	Files.Reset();
	List->Select(FString());
	WantedType = 0;
	WantedEnding = 0;
	SuggestIds();
	RebuildSounds();
}

void SAnimImporter::EditAsset(const FAssetData& Asset)
{
	TArray<FString> Lines;
	if (AnimImporter::Read(Asset, Edit, Request, Lines))
	{
		WantedType = 0;
		WantedEnding = 0;
		Files.Reset();
		ShowPreview();
		List->Select(FString());
		for (const TWeakObjectPtr<UAnimMontage>& Montage : Edit.Montages)
		{
			if (Edit.MoveId > 0 && Montage.IsValid() && List->Select(Montage->GetPathName()))
			{
				break;
			}
		}
	}
	RebuildSounds();
	AddLogs(Lines);
}

void SAnimImporter::SuggestIds(bool bMove, bool bUnlock)
{
	int32 MoveId = 0;
	int32 UnlockId = 0;
	MoveMaker::SuggestIds(MoveId, UnlockId);
	if (bMove && MoveId > 0) Request.MoveId = MoveId;
	if (bUnlock && UnlockId > 0) Request.UnlockId = UnlockId;
}

void SAnimImporter::RefreshList()
{
	TArray<FMadeItem> Items;
	for (const FMadeEntry& Move : MoveMaker::AllMade())
	{
		Items.Add({ Move.Montage, { FString::FromInt(Move.Id), Move.Name, Move.Type, Move.Set } });
	}
	List->SetItems(Items);
}

void SAnimImporter::MakeNew()
{
	if (Import())
	{
		RefreshList();
		if (!IsEditing())
		{
			SuggestIds();
		}
	}
}

void SAnimImporter::SaveEdit()
{
	TArray<FString> Lines = { TEXT("---- save") };
	const FAssetData First = [this]()
	{
		for (const TWeakObjectPtr<UAnimMontage>& Montage : Edit.Montages)
		{
			if (Montage.IsValid())
			{
				return FAssetData(Montage.Get());
			}
		}
		return FAssetData();
	}();
	const bool bGood = AnimImporter::Save(Edit, Request, Files.Num() > 0, Lines);
	AddLogs(Lines);
	if (bGood && (Files.Num() > 0 || HasParts()))
	{
		MakeNew();
	}
	else if (bGood && First.IsValid())
	{
		TArray<FString> Ignored;
		AnimImporter::Read(First, Edit, Request, Ignored);
		RebuildSounds();
		RefreshList();
	}
}

void SAnimImporter::DeleteEdited()
{
	TArray<FString> Lines;
	FAEWDeletePlan Plan;
	if (!AnimImporter::PlanDelete(Edit, Plan, Lines))
	{
		AddLogs(Lines);
		return;
	}
	if (!AEWDelete::Ask(Plan))
	{
		return;
	}
	AddLog(TEXT("---- delete ") + Plan.What);
	Preview->SetMove(nullptr, nullptr, nullptr);
	if (Plan.Packages.Contains(FPackageName::ObjectPathToPackageName(Request.NotifySource)))
	{
		Request.NotifySource.Reset();
	}
	Lines.Add(AEWDelete::Run(Plan, Lines) ? TEXT("Done.") : TEXT("Failed - see the errors above."));
	AddLogs(Lines);
	RefreshList();
	StartNew();
}

TSharedRef<SWidget> SAnimImporter::MakeFrame(int32* Target, int32 Unset)
{
	return SNew(SEditableTextBox)
		.Text_Lambda([Target, Unset]() { return *Target == Unset ? FText::GetEmpty() : FText::FromString(FString::FromInt(*Target)); })
		.OnTextChanged_Lambda([Target, Unset](const FText& Text)
		{
			const FString Value = Text.ToString().TrimStartAndEnd();
			if (Value.IsEmpty())
			{
				*Target = Unset;
			}
			else if (Value.IsNumeric())
			{
				*Target = FMath::Max(FCString::Atoi(*Value), Unset);
			}
		});
}

TSharedRef<SWidget> SAnimImporter::MakeSound(FAnimEventPick* Event)
{
	return SNew(SClassPropertyEntryBox)
		.MetaClass(UAnimNotify::StaticClass())
		.AllowNone(true)
		.SelectedClass_Lambda([Event]() -> const UClass* { return Event->NotifyClass.IsEmpty() ? nullptr : FSoftClassPath(Event->NotifyClass).TryLoadClass<UAnimNotify>(); })
		.OnSetClass_Lambda([Event](const UClass* Class) { Event->NotifyClass = Class ? Class->GetPathName() : FString(); });
}

void SAnimImporter::ReadSounds()
{
	AllSounds.Reset();
	const FString Root = TEXT("/Game/GameData/Assets/AnimationEvent/AnimNotify/Sound/");
	TArray<FString> Found;
	IFileManager::Get().FindFilesRecursive(Found, *FPackageName::LongPackageNameToFilename(Root), TEXT("*.uasset"), true, false);
	for (const FString& File : Found)
	{
		const FString Name = FPaths::GetBaseFilename(File);
		FString Package;
		if ((Name.StartsWith(TEXT("BP_sfx_")) || Name.StartsWith(TEXT("BP_vo_"))) && FPackageName::TryConvertFilenameToLongPackageName(File, Package))
		{
			AllSounds.Add(MakeShared<FString>(Package + TEXT(".") + Name + TEXT("_C")));
		}
	}
	TArray<FAssetData> Cues;
	FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get().GetAssetsByClass(TEXT("SoundAtomCue"), Cues, true);
	for (const FAssetData& Cue : Cues)
	{
		AllSounds.Add(MakeShared<FString>(Cue.ObjectPath.ToString()));
	}
	AllSounds.Sort([](const TSharedPtr<FString>& A, const TSharedPtr<FString>& B) { return MoveMaker::SoundName(*A) < MoveMaker::SoundName(*B); });
}

void SAnimImporter::SearchSounds(const FString& Words)
{
	TArray<FString> Parts;
	Words.ParseIntoArrayWS(Parts);
	ShownSounds.Reset();
	for (const TSharedPtr<FString>& Sound : AllSounds)
	{
		const FString Name = MoveMaker::SoundName(*Sound);
		if (!Parts.ContainsByPredicate([&Name](const FString& Word) { return !Name.Contains(Word); }))
		{
			ShownSounds.Add(Sound);
		}
	}
	if (SoundView.IsValid())
	{
		SoundView->RequestListRefresh();
	}
}

TSharedRef<SWidget> SAnimImporter::MakeSoundMenu(int32 Row)
{
	SearchSounds(FString());
	return SNew(SBox).WidthOverride(380.f).HeightOverride(420.f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(2)
			[
				SNew(SSearchBox).OnTextChanged_Lambda([this](const FText& Text) { SearchSounds(Text.ToString()); })
			]
			+ SVerticalBox::Slot().FillHeight(1.f)
			[
				SAssignNew(SoundView, SListView<TSharedPtr<FString>>)
				.ListItemsSource(&ShownSounds)
				.SelectionMode(ESelectionMode::Single)
				.OnGenerateRow_Lambda([](TSharedPtr<FString> Sound, const TSharedRef<STableViewBase>& Owner)
				{
					return SNew(STableRow<TSharedPtr<FString>>, Owner)[ SNew(STextBlock).Text(FText::FromString(MoveMaker::SoundName(*Sound))) ];
				})
				.OnSelectionChanged_Lambda([this, Row](TSharedPtr<FString> Sound, ESelectInfo::Type)
				{
					if (Sound.IsValid() && Request.Sounds.IsValidIndex(Row))
					{
						Request.Sounds[Row].Sound = *Sound;
						FSlateApplication::Get().DismissAllMenus();
					}
				})
			]
		];
}

TSharedRef<SWidget> SAnimImporter::MakeRoleMenu(int32 Row)
{
	FMenuBuilder Menu(true, nullptr);
	for (int32 Role = 0; Role < EMoveRole::Count; ++Role)
	{
		if (IsPartNeeded(Role) || Request.Existing[Role].IsValid() || !Request.PartFiles[Role].IsEmpty())
		{
			Menu.AddMenuEntry(FText::FromString(MoveMaker::RoleTitle(Role)), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([this, Row, Role]()
			{
				if (Request.Sounds.IsValidIndex(Row))
				{
					Request.Sounds[Row].Role = Role;
				}
			})));
		}
	}
	return Menu.MakeWidget();
}

TSharedRef<SWidget> SAnimImporter::MakeSoundRow(int32 Row)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(0.3f).Padding(0, 0, 4, 0)
		[
			AEWToolUI::ShowIf([this]() { return Request.bAddMove; },
				SNew(SComboButton)
				.OnGetMenuContent_Lambda([this, Row]() { return MakeRoleMenu(Row); })
				.ButtonContent()
				[
					SNew(STextBlock).Text_Lambda([this, Row]() { return Request.Sounds.IsValidIndex(Row) ? FText::FromString(MoveMaker::RoleTitle(Request.Sounds[Row].Role)) : FText::GetEmpty(); })
				])
		]
		+ SHorizontalBox::Slot().FillWidth(0.15f).Padding(0, 0, 4, 0)
		[
			SNew(SEditableTextBox)
			.ToolTipText(LOCTEXT("SoundFrameTip", "Frame of the animation."))
			.Text_Lambda([this, Row]() { return Request.Sounds.IsValidIndex(Row) ? FText::FromString(FString::FromInt(Request.Sounds[Row].Frame)) : FText::GetEmpty(); })
			.OnTextChanged_Lambda([this, Row](const FText& Text)
			{
				const FString Value = Text.ToString().TrimStartAndEnd();
				if (Request.Sounds.IsValidIndex(Row) && (Value.IsEmpty() || Value.IsNumeric()))
				{
					Request.Sounds[Row].Frame = FMath::Max(FCString::Atoi(*Value), 0);
				}
			})
		]
		+ SHorizontalBox::Slot().FillWidth(0.55f).Padding(0, 0, 4, 0)
		[
			SNew(SComboButton)
			.OnGetMenuContent_Lambda([this, Row]() { return MakeSoundMenu(Row); })
			.ButtonContent()
			[
				SNew(STextBlock).Text_Lambda([this, Row]()
				{
					return !Request.Sounds.IsValidIndex(Row) || Request.Sounds[Row].Sound.IsEmpty() ? LOCTEXT("PickSound", "Pick a sound") : FText::FromString(MoveMaker::SoundName(Request.Sounds[Row].Sound));
				})
			]
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			AEWToolUI::MakeButton(LOCTEXT("RemoveSound", "Remove"), FText::GetEmpty(), [this, Row]()
			{
				if (Request.Sounds.IsValidIndex(Row))
				{
					Request.Sounds.RemoveAt(Row);
				}
				RebuildSounds();
			})
		];
}

void SAnimImporter::RebuildSounds()
{
	SoundBox->ClearChildren();
	for (int32 Row = 0; Row < Request.Sounds.Num(); ++Row)
	{
		SoundBox->AddSlot().AutoHeight().Padding(0, 1)
		[
			MakeSoundRow(Row)
		];
	}
}

void SAnimImporter::PickTypical()
{
	const FTemplatePtr Typical = MoveMaker::TypicalTemplate(WantedType, EMoveEnding::Type(WantedEnding));
	Request.MoveTemplate = Typical.IsValid() ? Typical->Index : 0;
	if (!Typical.IsValid())
	{
		AddLog(TEXT("The game has no move of this type that ends like this. Pick another ending."));
	}
}

TSharedRef<SWidget> SAnimImporter::MakeTypePicker()
{
	return SAssignNew(TypeBox, SComboBox<FTypePtr>)
		.OptionsSource(&TypeOptions)
		.OnComboBoxOpening_Lambda([this]() { TypeOptions = MoveMaker::Types(); TypeBox->RefreshOptions(); })
		.OnGenerateWidget_Lambda([](FTypePtr Type) { return SNew(STextBlock).Text(FText::FromString(Type->Name)); })
		.OnSelectionChanged_Lambda([this](FTypePtr Type, ESelectInfo::Type)
		{
			if (Type.IsValid())
			{
				WantedType = Type->Category;
				if (WantedType > 0)
				{
					PickTypical();
				}
			}
		})
		[
			SNew(STextBlock).Text_Lambda([this]()
			{
				const FTypePtr* Type = TypeOptions.FindByPredicate([this](const FTypePtr& Option) { return Option->Category == WantedType; });
				return Type ? FText::FromString((*Type)->Name) : LOCTEXT("AnyType", "Any type");
			})
		];
}

TSharedRef<SWidget> SAnimImporter::MakeEndingPicker()
{
	for (int32 i = 0; i < EMoveEnding::Count; ++i)
	{
		EndingOptions.Add(MakeShared<int32>(i));
	}
	return SNew(SComboBox<TSharedPtr<int32>>)
		.OptionsSource(&EndingOptions)
		.OnGenerateWidget_Lambda([](TSharedPtr<int32> Ending) { return SNew(STextBlock).Text(FText::FromString(MoveMaker::EndingName(*Ending))); })
		.OnSelectionChanged_Lambda([this](TSharedPtr<int32> Ending, ESelectInfo::Type)
		{
			if (Ending.IsValid())
			{
				WantedEnding = *Ending;
				if (WantedType > 0)
				{
					PickTypical();
				}
			}
		})
		[
			SNew(STextBlock).Text_Lambda([this]() { return FText::FromString(MoveMaker::EndingName(WantedEnding)); })
		];
}

TSharedRef<SWidget> SAnimImporter::MakeTemplatePicker()
{
	return SAssignNew(TemplateButton, SComboButton)
		.OnGetMenuContent(this, &SAnimImporter::MakeTemplateList)
		.ButtonContent()
		[
			SNew(STextBlock).Text_Lambda([this]()
			{
				const FTemplatePtr Template = Request.MoveTemplate > 0 ? MoveMaker::FindTemplate(Request.MoveTemplate) : nullptr;
				return Template.IsValid() ? FText::FromString(Template->Label()) : LOCTEXT("NoTemplate", "None");
			})
		];
}

TSharedRef<SWidget> SAnimImporter::MakeTemplateList()
{
	SearchTemplates(FString());
	return SNew(SBox).WidthOverride(380.f).HeightOverride(420.f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(2)
			[
				SNew(SSearchBox).OnTextChanged_Lambda([this](const FText& Text) { SearchTemplates(Text.ToString()); })
			]
			+ SVerticalBox::Slot().FillHeight(1.f)
			[
				SAssignNew(TemplateView, SListView<FTemplatePtr>)
				.ListItemsSource(&ShownTemplates)
				.SelectionMode(ESelectionMode::Single)
				.OnGenerateRow_Lambda([](FTemplatePtr Template, const TSharedRef<STableViewBase>& Owner)
				{
					return SNew(STableRow<FTemplatePtr>, Owner)[ SNew(STextBlock).Text(FText::FromString(Template->Label())) ];
				})
				.OnSelectionChanged_Lambda([this](FTemplatePtr Template, ESelectInfo::Type)
				{
					if (Template.IsValid())
					{
						Request.MoveTemplate = Template->Index;
						TemplateButton->SetIsOpen(false);
					}
				})
			]
		];
}

void SAnimImporter::SearchTemplates(const FString& Words)
{
	TArray<FString> Parts;
	Words.ParseIntoArrayWS(Parts);
	ShownTemplates.Reset();
	for (const FTemplatePtr& Template : MoveMaker::Templates())
	{
		const FString Text = Template->Label();
		if (MoveMaker::Fits(*Template, WantedType, EMoveEnding::Type(WantedEnding)) && !Parts.ContainsByPredicate([&Text](const FString& Word) { return !Text.Contains(Word); }))
		{
			ShownTemplates.Add(Template);
		}
	}
	if (TemplateView.IsValid())
	{
		TemplateView->RequestListRefresh();
	}
}

void SAnimImporter::AddLog(const FString& Line)
{
	if (!LogText.IsEmpty())
	{
		LogText += TEXT("\n");
	}
	LogText += Line;
	UE_LOG(LogAEWAnimImporter, Log, TEXT("%s"), *Line);
}

void SAnimImporter::AddLogs(const TArray<FString>& Lines)
{
	for (const FString& Line : Lines)
	{
		AddLog(Line);
	}
}

TArray<FString> SAnimImporter::AskForFiles(bool bSeveral) const
{
	TArray<FString> Picked;
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	const void* Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
	if (Desktop && Desktop->OpenFileDialog(Parent, TEXT("Pick .fbx animations"), FEditorDirectories::Get().GetLastDirectory(ELastDirectory::FBX), FString(), TEXT("FBX animation (*.fbx)|*.fbx"),
		bSeveral ? EFileDialogFlags::Multiple : EFileDialogFlags::None, Picked) && Picked.Num() > 0)
	{
		FEditorDirectories::Get().SetLastDirectory(ELastDirectory::FBX, FPaths::GetPath(Picked[0]));
	}
	return Picked;
}

void SAnimImporter::AddFiles()
{
	const TArray<FString> Picked = AskForFiles(true);
	if (!Request.bAddMove)
	{
		for (const FString& File : Picked)
		{
			Files.AddUnique(File);
		}
		return;
	}
	TArray<FString> Loose;
	for (const FString& File : Picked)
	{
		const int32 Role = AnimImporter::RoleOf(File);
		if (Role < EMoveRole::Count)
		{
			Request.PartFiles[Role] = File;
		}
		else
		{
			Loose.Add(File);
		}
	}
	Loose.Sort();
	for (const FString& File : Loose)
	{
		int32 Role = 0;
		while (Role < EMoveRole::ReversalAttacker && !(IsPartShown(Role) && Request.PartFiles[Role].IsEmpty()))
		{
			++Role;
		}
		if (Role < EMoveRole::ReversalAttacker)
		{
			Request.PartFiles[Role] = File;
		}
		else
		{
			AddLog(FString::Printf(TEXT("%s: no free slot for it."), *FPaths::GetCleanFilename(File)));
		}
	}
}

void SAnimImporter::PickPart(int32 Role)
{
	const TArray<FString> Picked = AskForFiles(false);
	if (Picked.Num() > 0)
	{
		Request.PartFiles[Role] = Picked[0];
	}
}

bool SAnimImporter::HasParts() const
{
	for (const FString& File : Request.PartFiles)
	{
		if (!File.IsEmpty())
		{
			return true;
		}
	}
	return false;
}

bool SAnimImporter::IsPartNeeded(int32 Role) const
{
	const FTemplatePtr Template = Request.MoveTemplate > 0 ? MoveMaker::FindTemplate(Request.MoveTemplate) : nullptr;
	return Role < (Template.IsValid() ? Template->Parts() : 1);
}

bool SAnimImporter::IsPair() const
{
	return Request.bAddMove && (IsPartNeeded(EMoveRole::Opponent) || Request.Existing[EMoveRole::Opponent].IsValid());
}

bool SAnimImporter::IsPartShown(int32 Role) const
{
	if (!Request.PartFiles[Role].IsEmpty() || Request.Existing[Role].IsValid() || IsPartNeeded(Role))
	{
		return true;
	}
	const FTemplatePtr Template = Request.MoveTemplate > 0 ? MoveMaker::FindTemplate(Request.MoveTemplate) : nullptr;
	if (!Template.IsValid())
	{
		return Role == EMoveRole::Opponent;
	}
	return Role >= EMoveRole::ConnectAttacker ? Template->HasConnect() : Role >= EMoveRole::ReversalAttacker && Role - EMoveRole::ReversalAttacker < Template->ReversalParts();
}

TArray<int32> SAnimImporter::MissingParts() const
{
	TArray<int32> Missing;
	for (int32 Role = 0; Role < EMoveRole::Count; ++Role)
	{
		if (IsPartNeeded(Role) && Request.PartFiles[Role].IsEmpty() && !Request.Existing[Role].IsValid())
		{
			Missing.Add(Role);
		}
	}
	return Missing;
}

TSharedRef<SWidget> SAnimImporter::MakePart(int32 Role, const FText& Label)
{
	return AEWToolUI::ShowIf([this, Role]() { return IsPartShown(Role); }, AEWToolUI::MakeRow(Label,
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0, 0, 4, 0)
		[
			SNew(STextBlock)
			.ColorAndOpacity_Lambda([this, Role]() { return Request.PartFiles[Role].IsEmpty() ? FSlateColor::UseSubduedForeground() : FSlateColor::UseForeground(); })
			.ToolTipText_Lambda([this, Role]() { return FText::FromString(Request.PartFiles[Role]); })
			.Text_Lambda([this, Role]()
			{
				return !Request.PartFiles[Role].IsEmpty() ? FText::FromString(FPaths::GetBaseFilename(Request.PartFiles[Role]))
					: Request.Existing[Role].IsValid() ? FText::Format(LOCTEXT("KeepsPart", "keeps {0}"), FText::FromString(Request.Existing[Role]->GetName()))
					: LOCTEXT("NoPart", "none");
			})
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("PickPart", "..."), LOCTEXT("PickPartTip", "Pick the .fbx file."), [this, Role]() { PickPart(Role); })
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			AEWToolUI::MakeButton(LOCTEXT("ClearPart", "x"), LOCTEXT("ClearPartTip", "Forget this file."), [this, Role]() { Request.PartFiles[Role].Reset(); },
				TAttribute<bool>::Create([this, Role]() { return !Request.PartFiles[Role].IsEmpty(); }))
		]));
}

bool SAnimImporter::Import()
{
	AddLog(TEXT("---- import"));
	Preview->SetMove(nullptr, nullptr, nullptr);
	TArray<FString> Lines;
	TArray<UObject*> Assets;
	const bool bGood = AnimImporter::Import(Request.bAddMove ? TArray<FString>() : Files, Request, Assets, Lines);
	AddLogs(Lines);
	ShowResult(Assets);
	if (bGood)
	{
		Files.Reset();
		UObject* const* Montage = Assets.FindByPredicate([](const UObject* Asset) { return Asset->IsA<UAnimMontage>(); });
		if (Montage && (Request.bAddMove || IsEditing()))
		{
			RefreshList();
			EditAsset(FAssetData(*Montage));
		}
	}
	if (IsEditing() && !Preview->IsReady())
	{
		ShowPreview();
	}
	return bGood;
}

void SAnimImporter::ShowResult(const TArray<UObject*>& Assets)
{
	if (Assets.Num() > 0)
	{
		FContentBrowserModule& Browser = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser");
		Browser.Get().SyncBrowserToAssets(Assets);
	}
}

FText SAnimImporter::GetStatusText() const
{
	return !IsEditing() ? (Request.bAddMove ? LOCTEXT("StatusNew", "New move") : LOCTEXT("StatusAnimations", "New animations"))
		: FText::FromString(Edit.MoveId > 0 ? FString::Printf(TEXT("Editing move %d: %s"), Edit.MoveId, *Edit.Before.MoveName) : TEXT("Editing ") + Request.SetName);
}

FText SAnimImporter::GetFilesText() const
{
	if (Files.Num() == 0)
	{
		return IsEditing() ? LOCTEXT("KeepFiles", "Keeps its animations.") : LOCTEXT("NoFiles", "None picked.");
	}
	TArray<FString> Names;
	for (int32 i = 0; i < Files.Num() && i < 8; ++i)
	{
		Names.Add(FPaths::GetBaseFilename(Files[i]));
	}
	return FText::FromString(FString::Join(Names, TEXT(", ")) + (Files.Num() > 8 ? FString::Printf(TEXT(" and %d more"), Files.Num() - 8) : FString()));
}

FText SAnimImporter::GetMissingText() const
{
	TArray<FString> Names;
	for (const int32 Role : MissingParts())
	{
		Names.Add(MoveMaker::RoleTitle(Role));
	}
	return FText::Format(LOCTEXT("StillNeeded", "Still needed: {0}"), FText::FromString(FString::Join(Names, TEXT(", "))));
}

#undef LOCTEXT_NAMESPACE
