#include "SAcbEditor.h"
#include "AcbDocument.h"
#include "AcbImportBridge.h"
#include "AcbPreviewPlayer.h"

#include "DesktopPlatformModule.h"
#include "Editor.h"
#include "Dialogs/DlgPickPath.h"
#include "EditorStyleSet.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "IDesktopPlatform.h"
#include "ISettingsModule.h"
#include "IDetailsView.h"
#include "PropertyEditorModule.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Input/STextComboBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/STableRow.h"

#include "AEWPackaging.h"
#include "AEWTableUtils.h"
#include "AEWToolUI.h"
#include "AcbTableRows.h"
#include "AssetThumbnail.h"
#include "Engine/DataTable.h"
#include "Engine/PrimaryAssetLabel.h"
#include "Engine/Texture2D.h"
#include "FileHelpers.h"
#include "PropertyCustomizationHelpers.h"

#define LOCTEXT_NAMESPACE "AEWAcbEditor"

namespace AcbEditorColumns
{
	static const FName Id(TEXT("Id"));
	static const FName Name(TEXT("Name"));
	static const FName Categories(TEXT("Categories"));
	static const FName Waves(TEXT("Waves"));
	static const FName PlayMode(TEXT("PlayMode"));
	static const FName Length(TEXT("Length"));
	static const FName Audio(TEXT("Audio"));
}

namespace AcbEditorJukebox
{
	static const FName Title(TEXT("SongTitle"));
	static const FName Artist(TEXT("ArtistName"));
	static const FName Wrestler(TEXT("WrestlerOrTeamName"));
	static const FName Group(TEXT("TrackingGroup"));
	static const FName Cover(TEXT("JacketImage"));
}

namespace AcbEditorText
{
	static const TCHAR* DefaultCategory = TEXT("(automatic)");
	static const TCHAR* AudioFilter = TEXT("Audio (*.hca;*.adx;*.wav)|*.hca;*.adx;*.wav");
}

class SAcbCueTableRow : public SMultiColumnTableRow<TSharedPtr<FAcbCueRow>>
{
public:
	SLATE_BEGIN_ARGS(SAcbCueTableRow) {}
	SLATE_ARGUMENT(TSharedPtr<FAcbCueRow>, Item)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& Owner)
	{
		Item = InArgs._Item;
		SMultiColumnTableRow<TSharedPtr<FAcbCueRow>>::Construct(FSuperRowType::FArguments(), Owner);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& Column) override
	{
		FString Text;
		if (Column == AcbEditorColumns::Id) Text = FString::Printf(TEXT("%u"), Item->Id);
		else if (Column == AcbEditorColumns::Name) Text = Item->Name;
		else if (Column == AcbEditorColumns::Categories) Text = Item->Categories;
		else if (Column == AcbEditorColumns::Waves) Text = FString::FromInt(Item->NumWaveforms);
		else if (Column == AcbEditorColumns::PlayMode) Text = Item->PlayMode;
		else if (Column == AcbEditorColumns::Length) Text = Item->Length;
		else if (Column == AcbEditorColumns::Audio) Text = Item->Audio + (Item->bLoop ? TEXT(" (loop)") : TEXT(""));
		return SNew(SBox).Padding(FMargin(4.f, 1.f))
		[
			SNew(STextBlock).Text(FText::FromString(Text))
		];
	}

private:
	TSharedPtr<FAcbCueRow> Item;
};

void SAcbEditor::Construct(const FArguments& InArgs)
{
	const UAcbEditorSettings* Settings = GetDefault<UAcbEditorSettings>();
	bLoopNewTrack = Settings->bLoopNewTracks;

	for (uint8 Mode : { uint8(4), uint8(3), uint8(1), uint8(0) })
	{
		PlayModeValues.Add(Mode);
		PlayModeOptions.Add(MakeShared<FString>(UTF8_TO_TCHAR(AcbCore::SequenceTypeName(Mode))));
	}
	CategoryOptions.Add(MakeShared<FString>(AcbEditorText::DefaultCategory));
	RefreshPresets();

	auto IsOpen = [this]() { return Session.IsOpen(); };
	auto HasSelection = [this]() { return Session.IsOpen() && GetFirstSelected().IsValid(); };

	auto Enabled = [](TFunction<bool()> Fn) { return TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([Fn]() { return Fn(); })); };

	TSharedRef<SWidget> Toolbar = AEWToolUI::MakeToolbar(
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("New", "New..."), LOCTEXT("NewTip", "Make a cue sheet of your own, so it can't clash with other mods."),
				[this]() { OnNewClicked(); })
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("Open", "Open..."), LOCTEXT("OpenTip", "Open an .acb (with its .awb) or a cue sheet .uasset/.uexp."),
				[this]() { OnOpenClicked(); })
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("Reload", "Reload"), LOCTEXT("ReloadTip", "Discard changes and reload."),
				[this]() { OnReloadClicked(); }, Enabled(IsOpen))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(16, 0, 8, 0)
		[
			AEWToolUI::MakePrimaryButton(LOCTEXT("Save", "Save"),
				LOCTEXT("SaveTip", "Write the .acb/.awb, then import into the cue sheet folder (when Import after save is on in the settings)."),
				[this]() { OnSaveClicked(GetDefault<UAcbEditorSettings>()->bImportAfterSave); }, Enabled(IsOpen))
		]
		+ SHorizontalBox::Slot().FillWidth(1.f)
		[
			SNullWidget::NullWidget
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(16, 0, 0, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("Settings", "Settings..."), LOCTEXT("SettingsTip", "Project Settings > Plugins > ACB Editor"),
				[this]() { OpenSettings(); })
		],
		TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateLambda([this]() { return FText::FromString(Session.Describe()); })),
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
		[
			SNew(STextBlock)
			.ToolTipText(LOCTEXT("PendingTip", "DataTable changes made on the next Import."))
			.Text(this, &SAcbEditor::GetPendingText)
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(this, &SAcbEditor::GetSizeText)
			.ColorAndOpacity(this, &SAcbEditor::GetSizeColor)
		]);

	TSharedRef<SWidget> List =
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
		[
			SNew(SSearchBox)
			.HintText(LOCTEXT("Search", "Filter cues"))
			.OnTextChanged_Lambda([this](const FText& Text) { FilterText = Text.ToString(); ApplyFilter(); })
		]
		+ SVerticalBox::Slot().FillHeight(1.f)
		[
			SAssignNew(ListView, SListView<TSharedPtr<FAcbCueRow>>)
			.ListItemsSource(&VisibleRows)
			.SelectionMode(ESelectionMode::Multi)
			.OnGenerateRow(this, &SAcbEditor::OnGenerateRow)
			.OnSelectionChanged(this, &SAcbEditor::OnSelectionChanged)
			.HeaderRow
			(
				SNew(SHeaderRow)
				+ SHeaderRow::Column(AcbEditorColumns::Id).DefaultLabel(LOCTEXT("ColId", "Id")).FillWidth(0.07f)
				+ SHeaderRow::Column(AcbEditorColumns::Name).DefaultLabel(LOCTEXT("ColName", "Cue name")).FillWidth(0.33f)
				+ SHeaderRow::Column(AcbEditorColumns::Categories).DefaultLabel(LOCTEXT("ColCat", "Category")).FillWidth(0.15f)
				+ SHeaderRow::Column(AcbEditorColumns::Waves).DefaultLabel(LOCTEXT("ColWaves", "Waves")).FillWidth(0.06f)
				+ SHeaderRow::Column(AcbEditorColumns::PlayMode).DefaultLabel(LOCTEXT("ColMode", "Play mode")).FillWidth(0.13f)
				+ SHeaderRow::Column(AcbEditorColumns::Length).DefaultLabel(LOCTEXT("ColLength", "Length")).FillWidth(0.07f)
				+ SHeaderRow::Column(AcbEditorColumns::Audio).DefaultLabel(LOCTEXT("ColAudio", "Audio")).FillWidth(0.19f)
			)
		];

	TSharedRef<SWidget> Side = AEWToolUI::MakeSidePanel(
		SNew(SVerticalBox)

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			MakeSection(LOCTEXT("SelectedSection", "Selected cue"),
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
					[
						SNew(STextBlock).AutoWrapText(true)
						.Text_Lambda([this]()
						{
							const TArray<TSharedPtr<FAcbCueRow>> Selection = GetSelection();
							if (Selection.Num() == 0) return LOCTEXT("NoSelection", "No cue selected");
							if (Selection.Num() > 1) return FText::Format(LOCTEXT("MultiSelection", "{0} cues selected"), Selection.Num());
							const FAcbCueRow& Row = *Selection[0];
							return FText::FromString(FString::Printf(TEXT("%s  (id %u, %d wave(s)%s%s)"), *Row.Name, Row.Id, Row.NumWaveforms,
								Row.PlayMode.IsEmpty() ? TEXT("") : TEXT(", "), *Row.PlayMode));
						})
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
					[
						SNew(SButton).Text(LOCTEXT("Delete", "Delete"))
						.ToolTipText(LOCTEXT("DeleteTip", "Delete the selected cues."))
						.ButtonStyle(&FEditorStyle::Get(), "FlatButton.Danger")
						.ForegroundColor(FLinearColor::White)
						.IsEnabled_Lambda(HasSelection)
						.OnClicked_Lambda([this]() { DeleteSelected(); return FReply::Handled(); })
					]
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("Rename", "Rename"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f)[ MakeTextField(&RenameTo, LOCTEXT("RenameHint", "New name")) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
						[
							SNew(SButton).Text(LOCTEXT("RenameButton", "Rename"))
							.IsEnabled_Lambda(HasSelection)
							.OnClicked_Lambda([this]() { RenameSelected(); return FReply::Handled(); })
						])
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("Copy", "Copy"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f)[ MakeTextField(&CopyTo, LOCTEXT("CopyHint", "New name")) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
						[
							SNew(SButton).Text(LOCTEXT("CopyButton", "Copy"))
							.ToolTipText(LOCTEXT("CopyTip", "Duplicate this cue under a new name."))
							.IsEnabled_Lambda(HasSelection)
							.OnClicked_Lambda([this]() { CopySelected(); return FReply::Handled(); })
						])
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("SelectedCategory", "Category"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f)[ (SelectedCategoryCombo = MakeCategoryCombo(&SelectedCategory)).ToSharedRef() ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
						[
							SNew(SButton).Text(LOCTEXT("SetCategory", "Set"))
							.ToolTipText(LOCTEXT("SetCategoryTip", "Set this category on the selected cues."))
							.IsEnabled_Lambda(HasSelection)
							.OnClicked_Lambda([this]() { SetCategoryOfSelected(); return FReply::Handled(); })
						])
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("CueVolume", "Volume"), MakeVolumeSlider(false),
						LOCTEXT("CueVolumeRowTip", "Whole-cue volume multiplier (1.0 = unchanged). Drag or double-click to type. x removes it."))
				])
		]

		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).Padding(FMargin(0, 0, 0, 6))
			.Visibility_Lambda([this]() { return IsMusic() ? EVisibility::Visible : EVisibility::Collapsed; })
			[
				MakeJukeboxSection()
			]
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			MakeSection(LOCTEXT("VariationsLabel", "Tracks"),
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("Slot", "Track"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f)
						[
							SAssignNew(SlotCombo, STextComboBox)
							.OptionsSource(&SlotOptions)
							.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type)
							{
								SelectedSlot = FMath::Max(0, SlotOptions.IndexOfByKey(V));
								LoadTiming(false);
								LoadVolumes();
							})
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
						[
							SNew(SButton).Text(LOCTEXT("AddVariation", "Add..."))
							.ToolTipText(LOCTEXT("AddVariationTip", "Add files as tracks."))
							.IsEnabled_Lambda(HasSelection)
							.OnClicked_Lambda([this]() { AddVariations(); return FReply::Handled(); })
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
						[
							SNew(SButton).Text(LOCTEXT("ReplaceVariation", "Replace..."))
							.ToolTipText(LOCTEXT("ReplaceVariationTip", "Replace this track's audio (this cue only)."))
							.IsEnabled_Lambda(HasSelection)
							.OnClicked_Lambda([this]() { ReplaceVariation(); return FReply::Handled(); })
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
						[
							SNew(SButton).Text(LOCTEXT("RemoveVariation", "Remove"))
							.IsEnabled_Lambda(HasSelection)
							.OnClicked_Lambda([this]() { RemoveVariation(); return FReply::Handled(); })
						])
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("PlayMode", "Play mode"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f)[ MakePlayModeCombo(&SelectedPlayMode) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
						[
							SNew(SButton).Text(LOCTEXT("ApplyPlayMode", "Set"))
							.IsEnabled_Lambda(HasSelection)
							.OnClicked_Lambda([this]() { ApplyPlayMode(); return FReply::Handled(); })
						])
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("SlotVolume", "Volume"), MakeVolumeSlider(true),
						LOCTEXT("SlotVolumeRowTip", "This track's volume multiplier in this cue (1.0 = unchanged). x removes it."))
				])
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			MakeSection(LOCTEXT("TimingLabel", "Start and loop"),
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 2)
				[
					SNew(SAcbTimeline)
					.ToolTipText(LOCTEXT("TimelineTip", "Click or drag to play from a point. Drag S, [ and ] to move the start and loop points."))
					.IsEnabled_Lambda([this]() { return CachedTiming.bValid; })
					.NumFrames_Lambda([this]() { return CachedTiming.bValid ? CachedTiming.NumSamples : int64(0); })
					.SampleRate_Lambda([this]() { return CachedTiming.SamplingRate; })
					.Position_Lambda([this]() { return GetTimelinePosition(); })
					.Start_Lambda([this]() { return ParseTimingField(TimingStart); })
					.LoopStart_Lambda([this]() { return ParseTimingField(TimingLoopStart); })
					.LoopEnd_Lambda([this]() { return ParseTimingField(TimingLoopEnd); })
					.Loop_Lambda([this]() { return bTimingLoop; })
					.CanSetStart_Lambda([this]() { return CachedTiming.bCanSetStart; })
					.Peaks(&Peaks)
					.OnSeek_Lambda([this](int64 Frame) { SeekPreview(Frame); })
					.OnMarkerMoved_Lambda([this](EAcbTimelineMarker Marker, int64 Frame) { SetTimingMarker(Marker, Frame); })
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 2)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
					[
						SNew(SButton).Text(LOCTEXT("PreviewPlay", "Play"))
						.ToolTipText(LOCTEXT("PreviewPlayTip", "Play the track from the start point, looping like the cue."))
						.IsEnabled_Lambda(HasSelection)
						.OnClicked_Lambda([this]() { PreviewCue(false); return FReply::Handled(); })
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
					[
						SNew(SButton)
						.Text_Lambda([this]() { return Preview.IsValid() && Preview->IsPaused() ? LOCTEXT("PreviewResume", "Resume") : LOCTEXT("PreviewPause", "Pause"); })
						.IsEnabled_Lambda([this]() { return Preview.IsValid() && Preview->IsPlaying(); })
						.OnClicked_Lambda([this]() { Preview->SetPaused(!Preview->IsPaused()); return FReply::Handled(); })
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
					[
						SNew(SButton).Text(LOCTEXT("PreviewStop", "Stop"))
						.IsEnabled_Lambda([this]() { return Preview.IsValid() && Preview->IsPlaying(); })
						.OnClicked_Lambda([this]() { StopPreview(); return FReply::Handled(); })
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
					[
						SNew(SButton).Text(LOCTEXT("PreviewLoop", "Play loop end"))
						.ToolTipText(LOCTEXT("PreviewLoopTip", "Play from 4 s before the loop end to hear the loop."))
						.IsEnabled_Lambda([this, HasSelection]() { return HasSelection() && bTimingLoop; })
						.OnClicked_Lambda([this]() { PreviewCue(true); return FReply::Handled(); })
					]
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
					[
						SNew(STextBlock).Text(this, &SAcbEditor::GetPreviewText)
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
				[
					MakeRow(LOCTEXT("SetHere", "Set at playhead"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
						[
							SNew(SButton).Text(LOCTEXT("SetStartHere", "Start"))
							.IsEnabled_Lambda([this]() { return GetTimelinePosition() >= 0 && CachedTiming.bCanSetStart; })
							.OnClicked_Lambda([this]() { SetTimingMarker(EAcbTimelineMarker::Start, GetTimelinePosition()); return FReply::Handled(); })
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
						[
							SNew(SButton).Text(LOCTEXT("SetLoopStartHere", "Loop start"))
							.IsEnabled_Lambda([this]() { return GetTimelinePosition() >= 0; })
							.OnClicked_Lambda([this]() { SetTimingMarker(EAcbTimelineMarker::LoopStart, GetTimelinePosition()); return FReply::Handled(); })
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SButton).Text(LOCTEXT("SetLoopEndHere", "Loop end"))
							.IsEnabled_Lambda([this]() { return GetTimelinePosition() >= 0; })
							.OnClicked_Lambda([this]() { SetTimingMarker(EAcbTimelineMarker::LoopEnd, GetTimelinePosition()); return FReply::Handled(); })
						],
						LOCTEXT("SetHereTip", "Move the start or a loop point to the playhead."))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("StartAt", "Start at"), MakeTextField(&TimingStart, LOCTEXT("StartAtHint", "0")),
						LOCTEXT("StartAtTip", "Where playback starts (ms precision)."))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("LoopRow", "Loop"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 6, 0)
						[
							SNew(SCheckBox)
							.IsChecked_Lambda([this]() { return bTimingLoop ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
							.OnCheckStateChanged_Lambda([this](ECheckBoxState S) { bTimingLoop = S == ECheckBoxState::Checked; })
						]
						+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)[ MakeTextField(&TimingLoopStart, LOCTEXT("LoopStartHint", "Loop start")) ]
						+ SHorizontalBox::Slot().FillWidth(1.f)[ MakeTextField(&TimingLoopEnd, LOCTEXT("LoopEndHint", "Loop end")) ],
						LOCTEXT("LoopRowTip", "Off plays to the end. On loops from end back to start."))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(SCheckBox)
						.ToolTipText(LOCTEXT("SamplesTip", "Enter samples instead of seconds."))
						.IsChecked_Lambda([this]() { return bTimingSamples ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState S) { SetTimingUnits(S == ECheckBoxState::Checked); })
						[
							SNew(STextBlock).Text(LOCTEXT("Samples", "Samples"))
						]
					]
					+ SHorizontalBox::Slot().FillWidth(1.f)
					+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
					[
						SNew(SButton).Text(LOCTEXT("ResetTiming", "Reload"))
						.ToolTipText(LOCTEXT("ResetTimingTip", "Show current values."))
						.IsEnabled_Lambda(HasSelection)
						.OnClicked_Lambda([this]() { LoadTiming(true); return FReply::Handled(); })
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
					[
						SNew(SButton).Text(LOCTEXT("ApplyTiming", "Apply"))
						.IsEnabled_Lambda([this]() { return CachedTiming.bValid; })
						.OnClicked_Lambda([this]() { ApplyTiming(); return FReply::Handled(); })
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
				[
					SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Text_Lambda([this]()
					{
						const FAcbSlotTiming& T = CachedTiming;
						if (!T.bValid) return FText::GetEmpty();
						FString Line = FString::Printf(TEXT("Audio %.3fs = %lld samples at %d Hz."), T.SamplingRate ? double(T.NumSamples) / T.SamplingRate : 0.0,
							T.NumSamples, T.SamplingRate);
						if (!T.bCanSetStart) Line += TEXT(" No track, so no start point.");
						if (T.SharedBy > 1) Line += FString::Printf(TEXT(" Shared by %d cues; a new loop gives this cue its own copy."), T.SharedBy);
						if (T.bWaveformLoops && !T.bLoop) Line += TEXT(" Loop points off for this cue.");
						return FText::FromString(Line);
					})
				])
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			MakeSection(LOCTEXT("AddTrackSection", "Add audio"),
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("AudioFile", "Audio"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text_Lambda([this]()
							{
								return NewAudioFile.IsEmpty() ? LOCTEXT("NoFile", "(none)") : FText::FromString(FPaths::GetCleanFilename(NewAudioFile));
							})
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
						[
							SNew(SButton).Text(LOCTEXT("Browse", "Browse..."))
							.ToolTipText(LOCTEXT("BrowseTip", "Pick an .hca, .adx or .wav file."))
							.OnClicked_Lambda([this]()
							{
								TArray<FString> Files;
								if (PickFiles(TEXT("Audio file"), AcbEditorText::AudioFilter, false, GetDefault<UAcbEditorSettings>()->LastAudioFolder, Files) && Files.Num() > 0)
								{
									NewAudioFile = Files[0];
									UpdateGameCues();
									RememberFolder(Files[0]);
								}
								return FReply::Handled();
							})
						])
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("Preset", "Preset"),
						SAssignNew(PresetCombo, STextComboBox)
						.OptionsSource(&PresetOptions)
						.InitiallySelectedItem(PresetOptions[0])
						.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type)
						{
							if (!bRefreshingPresets)
							{
								ApplyPreset(PresetOptions.IndexOfByKey(V));
							}
						}),
						LOCTEXT("PresetTip", "Fills the rows below. Every cue plays the same audio."))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
				[
					SNew(SBorder)
					.BorderImage(FEditorStyle::GetBrush("ToolPanel.DarkGroupBorder"))
					.Padding(4.f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 2)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().FillWidth(0.6f)
							[
								SNew(STextBlock).Text(LOCTEXT("ColCueName", "Cue name")).ColorAndOpacity(FSlateColor::UseSubduedForeground())
							]
							+ SHorizontalBox::Slot().FillWidth(0.4f).Padding(4, 0, 0, 0)
							[
								SNew(STextBlock).Text(LOCTEXT("ColCueCategory", "Category")).ColorAndOpacity(FSlateColor::UseSubduedForeground())
							]
							+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
							[
								SNew(SBox).WidthOverride(22.f)
							]
						]
						+ SVerticalBox::Slot().AutoHeight()
						[
							SAssignNew(CueRowsBox, SVerticalBox)
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
						[
							SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.Text(this, &SAcbEditor::GetGameCuesText)
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
						[
							SNew(SHorizontalBox)
							+ SHorizontalBox::Slot().AutoWidth()
							[
								SNew(SButton).Text(LOCTEXT("AddCueRow", "+ cue"))
								.ToolTipText(LOCTEXT("AddCueRowTip", "Add a cue that plays the same audio."))
								.OnClicked_Lambda([this]()
								{
									CueTemplates.Add(MakeShared<FAcbCueTemplate>());
									RebuildCueRows();
									UpdateGameCues();
									return FReply::Handled();
								})
							]
							+ SHorizontalBox::Slot().FillWidth(1.f)
							+ SHorizontalBox::Slot().AutoWidth()
							[
								SNew(SButton).Text(LOCTEXT("ResetCueRows", "Reset"))
								.ToolTipText(LOCTEXT("ResetCueRowsTip", "Reset the rows to the preset."))
								.OnClicked_Lambda([this]() { ApplyPreset(CurrentPreset); return FReply::Handled(); })
							]
						]
					]
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("Loop", "Loop"),
						SNew(SCheckBox)
						.IsChecked_Lambda([this]() { return bLoopNewTrack ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState S) { bLoopNewTrack = S == ECheckBoxState::Checked; }),
						LOCTEXT("LoopTip", "Uses the HCA's loop points, else the whole file."))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("TableRows", "DataTables"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.AutoWrapText(true)
							.ColorAndOpacity(FSlateColor::UseSubduedForeground())
							.Text_Lambda([this]()
							{
								return TableCandidates.Num() == 0
									? LOCTEXT("NoTableRows", "No table has rows for this kind of cue.")
									: LOCTEXT("SomeTableRows", "Rows copied on Save:");
							})
						]
						+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
						[
							SNew(SButton).Text(LOCTEXT("FindTableRows", "Find"))
							.ToolTipText(LOCTEXT("FindTableRowsTip", "Look again for rows of the same kind of cue."))
							.IsEnabled_Lambda(IsOpen)
							.OnClicked_Lambda([this]() { FindTableRows(); return FReply::Handled(); })
						],
						LOCTEXT("TableRowsTip", "Rows the game has for this kind of cue. Save copies each into its New Table."))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SAssignNew(TableRowsBox, SVerticalBox)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 0)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f)
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text(LOCTEXT("AddTrack", "Add"))
						.ButtonStyle(&FEditorStyle::Get(), "FlatButton.Success")
						.ForegroundColor(FLinearColor::White)
						.IsEnabled_Lambda(IsOpen)
						.OnClicked_Lambda([this]() { AddTrack(); return FReply::Handled(); })
					]
				])
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			MakeSection(LOCTEXT("SharingLabel", "Share audio"),
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("Source", "Source"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f)[ MakeTextField(&AudioSourceName, LOCTEXT("SourceHint", "Cue")) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
						[
							SNew(SButton).Text(LOCTEXT("SourceFromSelection", "Use selected"))
							.OnClicked_Lambda([this]() { SetAudioSourceFromSelection(); return FReply::Handled(); })
						])
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeRow(LOCTEXT("NewFromSource", "New cue"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(0.55f)[ MakeTextField(&FromSourceName, LOCTEXT("NewFromSourceHint", "Name")) ]
						+ SHorizontalBox::Slot().FillWidth(0.45f).Padding(4, 0, 0, 0)[ MakeCategoryCombo(&FromSourceCategory) ]
						+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
						[
							SNew(SButton).Text(LOCTEXT("AddFromSource", "Add"))
							.ToolTipText(LOCTEXT("AddFromSourceTip", "Create a cue that plays the source's audio."))
							.IsEnabled_Lambda(IsOpen)
							.OnClicked_Lambda([this]() { AddCueFromSource(); return FReply::Handled(); })
						],
						LOCTEXT("NewFromSourceTip", "Reuse audio without storing it twice."))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0).HAlign(HAlign_Right)
				[
					SNew(SButton).Text(LOCTEXT("PointAtSource", "Apply to selected"))
					.ToolTipText(LOCTEXT("PointAtSourceTip", "Selected cues play the source's audio, keeping their settings."))
					.IsEnabled_Lambda(HasSelection)
					.OnClicked_Lambda([this]() { PointSelectedAtSource(); return FReply::Handled(); })
				],
				true)
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			MakeSection(LOCTEXT("AwbSection", "AWB"),
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
				[
					SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Text(LOCTEXT("AwbHelp", "Saves in the opened layout. Merging puts all audio in the .acb."))
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(8, 0, 0, 0).VAlign(VAlign_Center)
				[
					SNew(SButton).Text(LOCTEXT("Merge", "Merge into ACB"))
					.IsEnabled_Lambda([this]() { return Session.IsOpen() && Session.Doc().StreamAwb() != nullptr; })
					.OnClicked_Lambda([this]() { MergeNow(); return FReply::Handled(); })
				],
				true)
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			MakeSection(LOCTEXT("ImportSection", "Import"),
				MakeRow(LOCTEXT("ImportFolder", "Folder"),
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.AutoWrapText(true)
						.ColorAndOpacity_Lambda([this]() { return ImportFolder.IsEmpty() ? FSlateColor::UseSubduedForeground() : FSlateColor::UseForeground(); })
						.Text_Lambda([this]() { return ImportFolder.IsEmpty() ? LOCTEXT("ImportFolderNone", "(asks on Save)") : FText::FromString(ImportFolder); })
					]
					+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
					[
						AEWToolUI::MakeButton(LOCTEXT("ChangeImportFolder", "Change..."), LOCTEXT("ChangeImportFolderTip", "Pick the import folder."),
							[this]()
							{
								FString Picked;
								if (PickCueSheetFolder(Picked))
								{
									AddLog(TEXT("Import folder: ") + Picked);
								}
							}, Enabled([this]() { return Session.IsOpen() && !Session.HasTemplate(); }))
					],
					LOCTEXT("ImportFolderTip", "Where Save imports. Also set by right-clicking a Content Browser folder.")))
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakePackagingSection(&ChunkId, [this]()
			{
				return Session.IsOpen() && !ImportFolder.IsEmpty() ? ImportFolder / (TEXT("PAL_") + Session.GetCueSheetName()) : FString();
			})
		]

		+ SVerticalBox::Slot().AutoHeight()
		[
			MakeSection(LOCTEXT("SettingsArea", "Settings"),
				SNew(SBox).MaxDesiredHeight(500.f)
				[
					MakeSettingsView()
				],
				true)
		]);

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ Toolbar ]
		+ SVerticalBox::Slot().FillHeight(1.f)[ AEWToolUI::MakeBody(List, Side, &LogText) ]
	];

	ApplyPreset(0);
	GetMutableDefault<UAcbEditorSettings>()->OnSettingChanged().AddSP(this, &SAcbEditor::OnSettingsChanged);

	AddLog(TEXT("Open an .acb or cue sheet .uasset to start."));
}

TSharedRef<SWidget> SAcbEditor::MakeRow(const FText& Label, TSharedRef<SWidget> Content, const FText& Tooltip)
{
	return AEWToolUI::MakeRow(Label, Content, Tooltip);
}

TSharedRef<SWidget> SAcbEditor::MakeSection(const FText& Title, TSharedRef<SWidget> Content, bool bCollapsed)
{
	return AEWToolUI::MakeSection(Title, Content, bCollapsed);
}

bool SAcbEditor::IsMusic() const
{
	return Session.IsOpen() && Session.GetBaseSheetName().Equals(TEXT("music"), ESearchCase::IgnoreCase);
}

TSharedRef<SWidget> SAcbEditor::MakeJukeboxText(FName Field)
{
	return SNew(SEditableTextBox)
		.Text_Lambda([this, Field]() { return FText::FromString(Jukebox.Values.FindRef(Field)); })
		.HintText_Lambda([this, Field]() { return FText::FromString(Jukebox.Automatic.FindRef(Field)); })
		.OnTextCommitted_Lambda([this, Field](const FText& Text, ETextCommit::Type How)
		{
			if (How != ETextCommit::OnCleared)
			{
				SetJukebox(Field, Text.ToString().TrimStartAndEnd());
			}
		});
}

TSharedRef<SWidget> SAcbEditor::MakeJukeboxSection()
{
	using namespace AcbEditorJukebox;
	ThumbnailPool = MakeShared<FAssetThumbnailPool>(4);
	const TAttribute<bool> CanEdit = TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return CanEditJukebox(); }));
	return MakeSection(LOCTEXT("JukeboxSection", "Jukebox"),
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
		[
			SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.Text(this, &SAcbEditor::GetJukeboxText)
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SVerticalBox)
			.IsEnabled(CanEdit)
			+ SVerticalBox::Slot().AutoHeight()[ MakeRow(LOCTEXT("JukeTitle", "Song title"), MakeJukeboxText(Title), LOCTEXT("JukeTitleTip", "Also the name of its unlock item.")) ]
			+ SVerticalBox::Slot().AutoHeight()[ MakeRow(LOCTEXT("JukeArtist", "Artist"), MakeJukeboxText(Artist)) ]
			+ SVerticalBox::Slot().AutoHeight()[ MakeRow(LOCTEXT("JukeWrestler", "Wrestler/team"), MakeJukeboxText(Wrestler), LOCTEXT("JukeWrestlerTip", "Whose theme it is.")) ]
			+ SVerticalBox::Slot().AutoHeight()
			[
				MakeRow(LOCTEXT("JukeGroup", "Group"),
					SAssignNew(JukeboxGroupCombo, STextComboBox)
					.OptionsSource(&JukeboxGroups)
					.OnSelectionChanged_Lambda([this](TSharedPtr<FString> V, ESelectInfo::Type How)
					{
						if (V.IsValid() && How != ESelectInfo::Direct)
						{
							SetJukebox(Group, *V);
						}
					}),
					LOCTEXT("JukeGroupTip", "The game's kind of song. Main = main roster."))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				MakeRow(LOCTEXT("JukeCover", "Cover"),
					SNew(SObjectPropertyEntryBox)
					.AllowedClass(UTexture2D::StaticClass())
					.ObjectPath_Lambda([this]()
					{
						const FString* Set = Jukebox.Values.Find(Cover);
						return Set && !Set->IsEmpty() ? *Set : Jukebox.Automatic.FindRef(Cover);
					})
					.OnObjectChanged_Lambda([this](const FAssetData& Asset) { if (Asset.IsValid()) { SetJukebox(Cover, Asset.ObjectPath.ToString()); } })
					.ThumbnailPool(ThumbnailPool)
					.AllowClear(false),
					LOCTEXT("JukeCoverTip", "A picture of your own is packed with the cue sheet."))
			]
		]);
}

FText SAcbEditor::GetJukeboxText() const
{
	switch (Jukebox.Kind)
	{
	case EJukebox::Planned:
		return LOCTEXT("JukePlanned", "New song, added on Save. Empty = the grey text.");
	case EJukebox::Listed:
		return FText::Format(LOCTEXT("JukeListed", "Song {0}. Changes are saved right away."), FText::FromName(Jukebox.Row));
	case EJukebox::GameRow:
		return LOCTEXT("JukeGame", "The game's own song.");
	case EJukebox::NotListed:
		return LOCTEXT("JukeNotListed", "This cue isn't in the jukebox.");
	default:
		return LOCTEXT("JukeNone", "Add a song or select one of its cues.");
	}
}

void SAcbEditor::LoadJukebox(const FString& Cue)
{
	using namespace AcbEditorJukebox;
	Jukebox = FJukebox();
	const FAcbRowTable* Entry = IsMusic() && !Cue.IsEmpty() ? AcbTableRows::MusicTable() : nullptr;
	const UDataTable* Table = Entry ? AEWTables::Load(Entry->Table) : nullptr;
	if (!Table)
	{
		return;
	}
	if (JukeboxGroups.Num() == 0)
	{
		for (const FString& Option : AcbTableRows::GetEnumOptions(Table, Group))
		{
			JukeboxGroups.Add(MakeShared<FString>(Option));
		}
		JukeboxGroupCombo->RefreshOptions();
	}
	Jukebox.Cue = Cue;
	Jukebox.Kind = EJukebox::NotListed;
	const FName Fields[] = { Title, Artist, Wrestler, Group, Cover };
	Jukebox.Planned = PendingRows.IndexOfByPredicate([Entry, &Cue](const AcbTableRows::FPlannedRow& Row)
	{
		return !Row.bReplace && Row.Table == Entry->Table && Row.CueMap.FindKey(Cue) != nullptr;
	});
	if (Jukebox.Planned != INDEX_NONE)
	{
		const AcbTableRows::FPlannedRow& Row = PendingRows[Jukebox.Planned];
		Jukebox.Kind = EJukebox::Planned;
		for (const FName& Field : Fields)
		{
			Jukebox.Values.Add(Field, Row.Values.FindRef(Field));
			Jukebox.Automatic.Add(Field, AcbTableRows::GetAutomaticField(Row, Field));
		}
	}
	else
	{
		const FString* Before = RenamedCues.FindKey(Cue);
		const FString& InTable = Before ? *Before : Cue;
		const UDataTable* NewTable = AEWTables::Load(Entry->NewTable);
		Jukebox.Row = AcbTableRows::FindRowOfCue(NewTable, InTable);
		Jukebox.Kind = EJukebox::Listed;
		if (Jukebox.Row.IsNone())
		{
			NewTable = Table;
			Jukebox.Row = AcbTableRows::FindRowOfCue(Table, InTable);
			Jukebox.Kind = Jukebox.Row.IsNone() ? EJukebox::NotListed : EJukebox::GameRow;
		}
		for (const FName& Field : Fields)
		{
			Jukebox.Values.Add(Field, AcbTableRows::GetField(NewTable, Jukebox.Row, Field));
		}
	}
	const FString GroupName = Jukebox.Values.FindRef(Group).IsEmpty() ? Jukebox.Automatic.FindRef(Group) : Jukebox.Values.FindRef(Group);
	const TSharedPtr<FString>* Option = JukeboxGroups.FindByPredicate([&GroupName](const TSharedPtr<FString>& Name) { return *Name == GroupName; });
	JukeboxGroupCombo->SetSelectedItem(Option ? *Option : TSharedPtr<FString>());
}

void SAcbEditor::SetJukebox(FName Field, const FString& Value)
{
	LoadJukebox(FString(Jukebox.Cue));
	if (!CanEditJukebox() || Jukebox.Values.FindRef(Field).Equals(Value, ESearchCase::CaseSensitive))
	{
		return;
	}
	if (Jukebox.Kind == EJukebox::Planned)
	{
		TMap<FName, FString>& Values = PendingRows[Jukebox.Planned].Values;
		if (Value.IsEmpty())
		{
			Values.Remove(Field);
		}
		else
		{
			Values.Add(Field, Value);
		}
	}
	else
	{
		TArray<UPackage*> ToSave;
		TArray<FString> Lines;
		if (AcbTableRows::SetField(*AcbTableRows::MusicTable(), Jukebox.Row, Field, Value, ToSave, Lines))
		{
			AcbTableRows::RefreshComposites(ToSave);
			if (Field == AcbEditorJukebox::Cover)
			{
				LabelJukeboxPictures(ToSave);
			}
			UEditorLoadingAndSavingUtils::SavePackages(ToSave, true);
		}
		AddLogLines(Lines);
	}
	LoadJukebox(FString(Jukebox.Cue));
}

void SAcbEditor::LabelJukeboxPictures(TArray<UPackage*>& ToSave)
{
	const FAcbRowTable* Entry = IsMusic() && !ImportFolder.IsEmpty() ? AcbTableRows::MusicTable() : nullptr;
	const FString LabelPackage = ImportFolder / (TEXT("PAL_") + Session.GetCueSheetName());
	const UPrimaryAssetLabel* Label = Entry ? AEWPackaging::FindLabelAsset(LabelPackage) : nullptr;
	if (!Label)
	{
		return;
	}
	TSet<FString> Cues;
	for (const TSharedPtr<FAcbCueRow>& Row : AllRows)
	{
		Cues.Add(Row->Name);
	}
	TArray<UObject*> Pictures;
	AcbTableRows::CollectOwnAssets(*Entry, Cues, AcbEditorJukebox::Cover, Pictures);
	Pictures.RemoveAll([Label](UObject* Picture) { return Label->ExplicitAssets.Contains(TSoftObjectPtr<UObject>(Picture)); });
	if (Pictures.Num() > 0)
	{
		TArray<FString> Lines;
		AEWPackaging::UpdateLabel(LabelPackage, Label->Rules.ChunkId, Pictures, Label->bLabelAssetsInMyDirectory, Label->Rules.bApplyRecursively, ToSave, &Lines);
		AddLogLines(Lines);
	}
}

TSharedRef<SWidget> SAcbEditor::MakeSettingsView()
{
	return AEWToolUI::MakeSettingsView(GetMutableDefault<UAcbEditorSettings>());
}

TSharedRef<SWidget> SAcbEditor::MakeTextField(FString* Target, const FText& Hint)
{
	return AEWToolUI::MakeTextField(Target, Hint);
}

TSharedRef<STextComboBox> SAcbEditor::MakeCategoryCombo(FString* Target, TSharedPtr<FAcbCueTemplate> Owner)
{
	TSharedPtr<FString> Initial = CategoryOptions[0];
	for (const TSharedPtr<FString>& Option : CategoryOptions)
	{
		if (*Option == *Target)
		{
			Initial = Option;
		}
	}
	TSharedRef<STextComboBox> Combo = SNew(STextComboBox)
		.OptionsSource(&CategoryOptions)
		.InitiallySelectedItem(Initial)
		.ToolTipText(LOCTEXT("CategoryTip", "Category. Empty = the same as similar game cues."))
		.OnSelectionChanged_Lambda([this, Target, Owner](TSharedPtr<FString> V, ESelectInfo::Type Info)
		{
			if (Owner.IsValid() && Info == ESelectInfo::Direct)
			{
				return;
			}
			*Target = (V.IsValid() && *V != AcbEditorText::DefaultCategory) ? *V : FString();
			if (Owner.IsValid())
			{
				UpdateGameCues();
			}
		});
	CategoryCombos.Add(Combo);
	return Combo;
}

TSharedRef<STextComboBox> SAcbEditor::MakePlayModeCombo(uint8* Target)
{
	const int32 Index = PlayModeValues.IndexOfByKey(*Target);
	return SNew(STextComboBox)
		.OptionsSource(&PlayModeOptions)
		.InitiallySelectedItem(PlayModeOptions[Index == INDEX_NONE ? 0 : Index])
		.OnSelectionChanged_Lambda([this, Target](TSharedPtr<FString> V, ESelectInfo::Type)
		{
			const int32 Picked = PlayModeOptions.IndexOfByKey(V);
			if (Picked != INDEX_NONE)
			{
				*Target = PlayModeValues[Picked];
			}
		});
}

void SAcbEditor::ApplyPreset(int32 PresetIndex)
{
	CurrentPreset = (PresetIndex >= 1 && PresetIndex - 1 < VisiblePresets.Num()) ? PresetIndex : 0;
	CueTemplates.Reset();
	if (PresetIndex >= 1 && PresetIndex - 1 < VisiblePresets.Num())
	{
		for (const FAcbCueTemplate& Cue : VisiblePresets[PresetIndex - 1].Cues)
		{
			FAcbCueTemplate Row = Cue;
			Row.Pattern = Row.Pattern.Replace(TEXT("{name}"), TEXT(""), ESearchCase::IgnoreCase);
			CueTemplates.Add(MakeShared<FAcbCueTemplate>(Row));
		}
	}
	if (CueTemplates.Num() == 0)
	{
		CueTemplates.Add(MakeShared<FAcbCueTemplate>());
	}
	RebuildCueRows();
	FindTableRows();
}

void SAcbEditor::ResetCueNames()
{
	const TArray<FAcbCueTemplate>* Preset = CurrentPreset >= 1 && CurrentPreset - 1 < VisiblePresets.Num() ? &VisiblePresets[CurrentPreset - 1].Cues : nullptr;
	for (int32 Index = 0; Index < CueTemplates.Num(); ++Index)
	{
		CueTemplates[Index]->Pattern = Preset && Preset->IsValidIndex(Index)
			? (*Preset)[Index].Pattern.Replace(TEXT("{name}"), TEXT(""), ESearchCase::IgnoreCase)
			: FString();
	}
}

void SAcbEditor::RefreshPresets()
{
	const FString Selected = PresetOptions.IsValidIndex(CurrentPreset) ? *PresetOptions[CurrentPreset] : FString();
	VisiblePresets = GetDefault<UAcbEditorSettings>()->GetPresetsFor(Session.IsOpen() ? Session.GetBaseSheetName() : FString());
	PresetOptions.Reset();
	PresetOptions.Add(MakeShared<FString>(TEXT("(single cue)")));
	for (const FAcbCuePreset& Preset : VisiblePresets)
	{
		PresetOptions.Add(MakeShared<FString>(Preset.Name));
	}
	const int32 Same = PresetOptions.IndexOfByPredicate([&Selected](const TSharedPtr<FString>& Option) { return *Option == Selected; });
	if (PresetCombo.IsValid())
	{
		TGuardValue<bool> Guard(bRefreshingPresets, true);
		PresetCombo->RefreshOptions();
		PresetCombo->SetSelectedItem(PresetOptions[Same == INDEX_NONE ? 0 : Same]);
	}
	if (Same == INDEX_NONE)
	{
		ApplyPreset(0);
	}
	else
	{
		CurrentPreset = Same;
		UpdateGameCues();
	}
}

void SAcbEditor::RequestCueRowsRebuild()
{
	RegisterActiveTimer(0.f, FWidgetActiveTimerDelegate::CreateLambda([this](double, float)
	{
		RebuildCueRows();
		return EActiveTimerReturnType::Stop;
	}));
}

void SAcbEditor::RebuildCueRows()
{
	if (!CueRowsBox.IsValid())
	{
		return;
	}
	CueRowsBox->ClearChildren();
	for (const TSharedPtr<FAcbCueTemplate>& Template : CueTemplates)
	{
		CueRowsBox->AddSlot().AutoHeight().Padding(0, 1)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(0.6f)
			[
				SNew(SEditableTextBox)
				.HintText(LOCTEXT("PatternHint", "cue name (empty = file name)"))
				.ToolTipText(LOCTEXT("PatternTip", "Cue name. Empty or ending in _ adds the file name. Starts with a game cue's whole name = gets that cue's settings, and can replace it in the tables."))
				.Text_Lambda([Template]() { return FText::FromString(Template->Pattern); })
				.OnTextChanged_Lambda([Template](const FText& T) { Template->Pattern = T.ToString(); })
				.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type) { UpdateGameCues(); })
			]
			+ SHorizontalBox::Slot().FillWidth(0.4f).Padding(4, 0, 0, 0)
			[
				MakeCategoryCombo(&Template->Category, Template)
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
			[
				SNew(SButton).Text(LOCTEXT("RemoveCueRow", "x"))
				.ToolTipText(LOCTEXT("RemoveCueRowTip", "Remove"))
				.OnClicked_Lambda([this, Template]()
				{
					CueTemplates.Remove(Template);
					if (CueTemplates.Num() == 0)
					{
						CueTemplates.Add(MakeShared<FAcbCueTemplate>());
					}
					RequestCueRowsRebuild();
					UpdateGameCues();
					return FReply::Handled();
				})
			]
		];
	}
}

TArray<SAcbEditor::FGameCue> SAcbEditor::FindGameCues() const
{
	TArray<FGameCue> Found;
	if (!Session.IsOpen())
	{
		return Found;
	}
	bool bWholeNames = true;
	TArray<FString> Names;
	for (const TSharedPtr<FAcbCueTemplate>& Row : CueTemplates)
	{
		Names.Add(FAcbEditorSession::CueNameFor(Row->Pattern, NewAudioFile));
		bWholeNames &= !Session.FindGameCueNamedIn(Names.Last()).IsEmpty();
	}
	for (int32 Index = 0; Index < CueTemplates.Num(); ++Index)
	{
		FGameCue Cue;
		Cue.Name = Session.FindGameCueFor(Names[Index], *CueTemplates[Index], VisiblePresets, bWholeNames, Cue.bByName);
		Found.Add(Cue);
	}
	return Found;
}

void SAcbEditor::UpdateGameCues()
{
	if (FindGameCues() != GameCues)
	{
		FindTableRows();
	}
}

FText SAcbEditor::GetGameCuesText() const
{
	TArray<FString> Names;
	for (const FGameCue& Cue : GameCues)
	{
		if (!Cue.Name.IsEmpty())
		{
			Names.AddUnique(Cue.Name);
		}
	}
	return Names.Num() == 0 ? LOCTEXT("GameCuesNone", "Sound settings: the sheet's usual ones")
		: FText::Format(LOCTEXT("GameCues", "Sound settings like {0}"), FText::FromString(FString::Join(Names, TEXT(", "))));
}

void SAcbEditor::FindTableRows()
{
	TableCandidates.Reset();
	GameCues = FindGameCues();
	TArray<FString> Names;
	for (const FGameCue& Cue : GameCues)
	{
		if (Cue.bByName && !Cue.Name.IsEmpty())
		{
			Names.AddUnique(Cue.Name);
		}
	}
	if (Session.IsOpen() && GetDefault<UAcbEditorSettings>()->bUpdateDataTables)
	{
		TArray<FString> Log;
		for (AcbTableRows::FPlannedRow& Row : AcbTableRows::Find(Names, Log))
		{
			TableCandidates.Add(MakeShared<AcbTableRows::FPlannedRow>(MoveTemp(Row)));
		}
		for (const FString& Line : Log)
		{
			AddLog(Line);
		}
	}
	RebuildTableRows();
}

void SAcbEditor::RebuildTableRows()
{
	if (!TableRowsBox.IsValid())
	{
		return;
	}
	TableRowsBox->ClearChildren();
	for (const TSharedPtr<AcbTableRows::FPlannedRow>& Candidate : TableCandidates)
	{
		const bool bHasNewTable = Candidate->NewTable.IsValid();
		const FString NewTableName = bHasNewTable ? Candidate->NewTable.GetAssetName() : FString(TEXT("no New Table set"));
		FString UsingRows;
		for (int32 Index = 0; Index < FMath::Min(Candidate->UsingRows.Num(), 6); ++Index)
		{
			UsingRows += (Index > 0 ? TEXT(", ") : TEXT("")) + Candidate->UsingRows[Index].ToString();
		}
		if (Candidate->UsingRows.Num() > 6)
		{
			UsingRows += FString::Printf(TEXT(" + %d more"), Candidate->UsingRows.Num() - 6);
		}
		TSharedRef<SVerticalBox> Fields = SNew(SVerticalBox);
		Fields->AddSlot().AutoHeight()
		[
			MakeRow(LOCTEXT("TableRowName", "Row name"),
				SNew(SEditableTextBox)
				.HintText(LOCTEXT("TableRowNameHint", "automatic"))
				.Text_Lambda([Candidate]() { return FText::FromString(Candidate->RowName); })
				.OnTextChanged_Lambda([Candidate](const FText& T) { Candidate->RowName = T.ToString(); }),
				LOCTEXT("TableRowNameTip", "Empty = next free ID, or the copied row's name with the new name."))
		];
		for (const AcbTableRows::FFieldInfo& Field : Candidate->Fields)
		{
			const FName Key = Field.Field;
			Fields->AddSlot().AutoHeight()
			[
				MakeRow(FText::FromString(Field.Label),
					SNew(SEditableTextBox)
					.HintText(FText::Format(LOCTEXT("TableFieldHint", "auto (copied: {0})"), FText::FromString(Field.TemplateValue.IsEmpty() ? TEXT("empty") : Field.TemplateValue)))
					.Text_Lambda([Candidate, Key]()
					{
						const FString* Value = Candidate->Values.Find(Key);
						return FText::FromString(Value ? *Value : FString());
					})
					.OnTextChanged_Lambda([Candidate, Key](const FText& T) { Candidate->Values.Add(Key, T.ToString()); }),
					LOCTEXT("TableFieldTip", "Empty = the copied value with the new name swapped in."))
			];
		}
		if (!Candidate->UnlockTemplateRow.IsNone())
		{
			Fields->AddSlot().AutoHeight()
			[
				MakeRow(LOCTEXT("TableUnlock", "Unlock item"),
					SNew(SCheckBox)
					.IsEnabled(Candidate->UnlockNewTable.IsValid())
					.IsChecked_Lambda([Candidate]() { return Candidate->bAddUnlock ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([Candidate](ECheckBoxState S) { Candidate->bAddUnlock = S == ECheckBoxState::Checked; })
					[
						SNew(STextBlock).Text(Candidate->UnlockNewTable.IsValid()
							? FText::Format(LOCTEXT("TableUnlockLabel", "Add one (copy of {0}) into {1}"), FText::FromName(Candidate->UnlockTemplateRow), FText::FromString(Candidate->UnlockNewTable.GetAssetName()))
							: FText::Format(LOCTEXT("TableUnlockNone", "Shares {0} (no Unlock New Table set)"), FText::FromName(Candidate->UnlockTemplateRow)))
					],
					LOCTEXT("TableUnlockTip", "Give the row its own unlock item. Off = share the template's."))
			];
		}

		TableRowsBox->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(SBorder)
			.BorderImage(FEditorStyle::GetBrush("ToolPanel.DarkGroupBorder"))
			.Padding(4.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SCheckBox)
					.IsEnabled(bHasNewTable)
					.IsChecked_Lambda([Candidate]() { return Candidate->bEnabled ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([Candidate](ECheckBoxState S) { Candidate->bEnabled = S == ECheckBoxState::Checked; })
					[
						SNew(STextBlock).AutoWrapText(true).Text_Lambda([Candidate, NewTableName, UsingRows]()
						{
							return Candidate->bReplace
								? FText::Format(LOCTEXT("TableReplaceLabel", "{0}: use the new cue in row(s) {1}"), FText::FromString(Candidate->TableName), FText::FromString(UsingRows))
								: FText::Format(LOCTEXT("TableRowLabel", "{0}: copy row {1} into {2}"),
									FText::FromString(Candidate->TableName), FText::FromName(Candidate->TemplateRow), FText::FromString(NewTableName));
						})
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(20, 2, 0, 0)
				[
					SNew(SCheckBox)
					.IsEnabled(bHasNewTable)
					.ToolTipText(LOCTEXT("TableReplaceTip", "On: the game's sound is replaced. Off: a new row is added."))
					.IsChecked_Lambda([Candidate]() { return Candidate->bReplace ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
					.OnCheckStateChanged_Lambda([Candidate](ECheckBoxState S) { Candidate->bReplace = S == ECheckBoxState::Checked; })
					[
						SNew(STextBlock).Text(LOCTEXT("TableReplace", "Replace existing"))
					]
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock)
					.Visibility_Lambda([Candidate]() { return !Candidate->bReplace && Candidate->CoveredCueFields < Candidate->CueFields ? EVisibility::Visible : EVisibility::Collapsed; })
					.AutoWrapText(true)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Text(FText::Format(LOCTEXT("TablePartial", "The row uses {0} cues; this replaces {1}. The rest use the new name's cues if found, else empty."),
						FText::AsNumber(Candidate->CueFields), FText::AsNumber(Candidate->CoveredCueFields)))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
				[
					SNew(SExpandableArea)
					.InitiallyCollapsed(true)
					.AreaTitle(LOCTEXT("TableValues", "Values"))
					.Visibility_Lambda([Candidate]() { return Candidate->bReplace ? EVisibility::Collapsed : EVisibility::Visible; })
					.IsEnabled_Lambda([Candidate]() { return Candidate->bEnabled; })
					.BodyContent()
					[
						Fields
					]
				]
			]
		];
	}
}

bool SAcbEditor::ConfirmDiscard()
{
	if (!Session.IsOpen() || !Session.Doc().IsModified())
	{
		return true;
	}
	return FMessageDialog::Open(EAppMsgType::YesNo, LOCTEXT("Discard", "Discard unsaved changes?")) == EAppReturnType::Yes;
}

bool SAcbEditor::PickFiles(const FString& Title, const FString& Types, bool bMultiple, const FString& DefaultFolder, TArray<FString>& OutFiles)
{
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	if (!Desktop)
	{
		return false;
	}
	const void* Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared());
	return Desktop->OpenFileDialog(Parent, Title, DefaultFolder, FString(), Types,
		bMultiple ? EFileDialogFlags::Multiple : EFileDialogFlags::None, OutFiles);
}

bool SAcbEditor::PickFolder(const FString& Title, const FString& DefaultFolder, FString& OutFolder)
{
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	if (!Desktop)
	{
		return false;
	}
	const void* Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared());
	return Desktop->OpenDirectoryDialog(Parent, Title, DefaultFolder, OutFolder);
}

void SAcbEditor::RememberFolder(const FString& Path)
{
	UAcbEditorSettings* Settings = GetMutableDefault<UAcbEditorSettings>();
	Settings->LastAudioFolder = FPaths::GetPath(Path);
	Settings->SaveConfig();
}

void SAcbEditor::OpenFile(const FString& AcbPath, const FString& AwbPath, const FString& CueSheetFolder)
{
	if (!ConfirmDiscard())
	{
		return;
	}
	StopPreview();
	ClearPending();
	if (!(Session.IsOpen() && FPaths::IsSamePath(Session.GetAcbPath(), AcbPath)) || !CueSheetFolder.IsEmpty())
	{
		ChunkId = 0;
		ImportFolder = CueSheetFolder;
	}
	FString Awb = AwbPath.IsEmpty() ? FAcbEditorSession::FindSiblingAwb(AcbPath) : AwbPath;
	FString Error;
	if (!Session.Open(AcbPath, Awb, Error))
	{
		AddLog(TEXT("ERROR: ") + Error);
		Refresh();
		return;
	}
	if (Awb.IsEmpty() && Session.Doc().UsesStreamingAwb())
	{
		if (FMessageDialog::Open(EAppMsgType::YesNo, LOCTEXT("PickAwb",
			"No .awb found next to this streaming ACB. Pick it now?\n\nWithout it you can't merge or add streaming audio.")) == EAppReturnType::Yes)
		{
			TArray<FString> Files;
			if (PickFiles(TEXT("Streaming AWB"), TEXT("AWB (*.awb)|*.awb"), false, FPaths::GetPath(AcbPath), Files) && Files.Num() > 0)
			{
				Awb = Files[0];
				if (!Session.Open(AcbPath, Awb, Error))
				{
					AddLog(TEXT("ERROR: ") + Error);
				}
			}
		}
	}
	AttachTemplate();
	AddLog(TEXT("Opened ") + AcbPath + (Session.GetAwbPath().IsEmpty() ? FString() : TEXT(" + ") + Session.GetAwbPath()));
	AudioSourceName.Reset();
	RefreshPresets();
	RefreshCategories();
	Refresh();
}

void SAcbEditor::OnOpenClicked()
{
	const FString Current = Session.IsOpen() ? FPaths::GetPath(Session.GetAcbPath()) : GetDefault<UAcbEditorSettings>()->LastAcbFolder;
	TArray<FString> Files;
	if (PickFiles(TEXT("Open cue sheet"), TEXT("Cue sheet (*.acb;*.uasset;*.uexp)|*.acb;*.uasset;*.uexp"), false, Current, Files) && Files.Num() > 0)
	{
		UAcbEditorSettings* Settings = GetMutableDefault<UAcbEditorSettings>();
		Settings->LastAcbFolder = FPaths::GetPath(Files[0]);
		Settings->SaveConfig();
		OpenFile(Files[0]);
	}
}

void SAcbEditor::OnReloadClicked()
{
	if (Session.IsOpen() && !FPaths::FileExists(Session.GetAcbPath()))
	{
		AddLog(TEXT("ERROR: ") + Session.GetCueSheetName() + TEXT(" hasn't been saved yet."));
	}
	else if (Session.IsOpen())
	{
		const FString Acb = Session.GetAcbPath();
		const FString Awb = Session.GetAwbPath();
		OpenFile(Acb, Awb);
	}
}

void SAcbEditor::AttachTemplate()
{
	Session.ClearTemplate();
	const FString Name = Session.GetCueSheetName();
	const FAcbGameSheet* Type = GetDefault<UAcbEditorSettings>()->FindTypeOf(Name, AcbImportBridge::FindCueSheetFolder(Name));
	if (!Type)
	{
		return;
	}
	FString Error;
	if (!Session.LoadTemplate(UAcbEditorSettings::GameSheetSettingsFile(*Type), Error))
	{
		AddLog(TEXT("ERROR: the built-in settings couldn't be read: ") + Error);
		return;
	}
	ImportFolder = UAcbEditorSettings::GameSheetFolder(*Type);
}

void SAcbEditor::OnNewClicked()
{
	if (!ConfirmDiscard())
	{
		return;
	}
	struct FNewSheet
	{
		FString Name;
		FString Error;
		TArray<TSharedPtr<FString>> Types;
		int32 Type = 0;
		bool bOk = false;
	};
	TSharedRef<FNewSheet> Choice = MakeShared<FNewSheet>();
	for (const FAcbGameSheet& Sheet : UAcbEditorSettings::GameSheets())
	{
		Choice->Types.Add(MakeShared<FString>(Sheet.Label));
	}

	auto Check = [Choice]() -> FString
	{
		const FString Name = Choice->Name.TrimStartAndEnd();
		if (Name.IsEmpty() || FAcbEditorSession::FromUtf8(AcbCore::AcbDocument::SanitizeCueName(FAcbEditorSession::ToUtf8(Name))) != Name)
		{
			return TEXT("Use only letters, digits and _.");
		}
		if (UAcbEditorSettings::IsGameSheet(Name))
		{
			return TEXT("The game has a cue sheet with that name.");
		}
		const FString Existing = AcbImportBridge::FindCueSheetFolder(Name);
		if (!Existing.IsEmpty())
		{
			return FString::Printf(TEXT("%s is already in %s."), *Name, *Existing);
		}
		if (FPackageName::DoesPackageExist(UAcbEditorSettings::GameSheetFolder(UAcbEditorSettings::GameSheets()[Choice->Type]) / Name))
		{
			return TEXT("The folder already has an asset with that name.");
		}
		const FString File = GetDefault<UAcbEditorSettings>()->GetOutputDirectory() / Name + TEXT(".acb");
		if (FPaths::FileExists(File))
		{
			return File + TEXT(" exists already. Open it, or use another name.");
		}
		return FString();
	};

	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(LOCTEXT("NewSheetTitle", "New cue sheet"))
		.ClientSize(FVector2D(480.f, 160.f))
		.SupportsMinimize(false)
		.SupportsMaximize(false);
	TWeakPtr<SWindow> WeakWindow = Window;
	auto CloseWindow = [WeakWindow]()
	{
		if (TSharedPtr<SWindow> Open = WeakWindow.Pin())
		{
			Open->RequestDestroyWindow();
		}
	};
	Window->SetContent(
		SNew(SBorder).BorderImage(FEditorStyle::GetBrush("ToolPanel.GroupBorder")).Padding(12.f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				MakeRow(LOCTEXT("NewSheetName", "Name"), MakeTextField(&Choice->Name, LOCTEXT("NewSheetNameHint", "mymod_music")),
					LOCTEXT("NewSheetNameTip", "Unique to your mod: two sheets with the same name overwrite each other."))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				MakeRow(LOCTEXT("NewSheetType", "Sound type"),
					SNew(STextComboBox)
					.OptionsSource(&Choice->Types)
					.InitiallySelectedItem(Choice->Types[0])
					.OnSelectionChanged_Lambda([Choice](TSharedPtr<FString> V, ESelectInfo::Type)
					{
						Choice->Type = FMath::Max(0, Choice->Types.IndexOfByKey(V));
					}),
					LOCTEXT("NewSheetTypeTip", "One sheet per type: a mod with music and chants has two."))
			]
			+ SVerticalBox::Slot().FillHeight(1.f).Padding(0, 6, 0, 0)
			[
				SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(1.f, 0.35f, 0.25f))
				.Text_Lambda([Choice]() { return FText::FromString(Choice->Error); })
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)
				[
					SNew(SButton).Text(LOCTEXT("NewSheetCreate", "Create"))
					.ButtonStyle(&FEditorStyle::Get(), "FlatButton.Success")
					.ForegroundColor(FLinearColor::White)
					.OnClicked_Lambda([Choice, Check, CloseWindow]()
					{
						Choice->Error = Check();
						if (Choice->Error.IsEmpty())
						{
							Choice->bOk = true;
							CloseWindow();
						}
						return FReply::Handled();
					})
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton).Text(LOCTEXT("NewSheetCancel", "Cancel"))
					.OnClicked_Lambda([CloseWindow]() { CloseWindow(); return FReply::Handled(); })
				]
			]
		]);
	GEditor->EditorAddModalWindow(Window);
	if (!Choice->bOk)
	{
		return;
	}

	StopPreview();
	const FString Name = Choice->Name.TrimStartAndEnd();
	const FAcbGameSheet& Type = UAcbEditorSettings::GameSheets()[Choice->Type];
	FString Error;
	if (!Session.NewSheet(UAcbEditorSettings::GameSheetSettingsFile(Type), Name, Error))
	{
		AddLog(TEXT("ERROR: ") + Error);
		return;
	}
	ClearPending();
	GetMutableDefault<UAcbEditorSettings>()->RememberOwnSheet(Name, Type);
	ChunkId = 0;
	ImportFolder = UAcbEditorSettings::GameSheetFolder(Type);
	AudioSourceName.Reset();
	RefreshPresets();
	RefreshCategories();
	Refresh();
	AddLog(FString::Printf(TEXT("New cue sheet %s in %s. Add audio, then Save."), *Name, *ImportFolder));
}

void SAcbEditor::OpenSettings()
{
	if (ISettingsModule* SettingsModule = FModuleManager::GetModulePtr<ISettingsModule>("Settings"))
	{
		SettingsModule->ShowViewer("Project", "Plugins", "AEWAcbEditor");
	}
}

void SAcbEditor::OpenForImportFolder(const FString& ContentFolder)
{
	if (Session.IsOpen() && FMessageDialog::Open(EAppMsgType::YesNo, FText::Format(LOCTEXT("UseOpenSheet",
		"Import the open cue sheet ({0}) into {1}?\n\nNo: open another .acb."),
		FText::FromString(Session.GetCueSheetName()), FText::FromString(ContentFolder))) == EAppReturnType::Yes)
	{
		SetImportFolder(ContentFolder);
		return;
	}
	const FString Current = Session.IsOpen() ? FPaths::GetPath(Session.GetAcbPath()) : GetDefault<UAcbEditorSettings>()->LastAcbFolder;
	TArray<FString> Files;
	if (PickFiles(TEXT("Open cue sheet to import into ") + ContentFolder, TEXT("Cue sheet (*.acb;*.uasset;*.uexp)|*.acb;*.uasset;*.uexp"), false, Current, Files) && Files.Num() > 0)
	{
		UAcbEditorSettings* Settings = GetMutableDefault<UAcbEditorSettings>();
		Settings->LastAcbFolder = FPaths::GetPath(Files[0]);
		Settings->SaveConfig();
		OpenFile(Files[0], FString(), ContentFolder);
	}
}

void SAcbEditor::SetImportFolder(const FString& ContentFolder)
{
	if (Session.HasTemplate())
	{
		AddLog(FString::Printf(TEXT("%s always goes into %s."), *Session.GetCueSheetName(), *ImportFolder));
		return;
	}
	ImportFolder = ContentFolder;
	AddLog(TEXT("Import folder: ") + ContentFolder);
}

bool SAcbEditor::PickCueSheetFolder(FString& OutFolder)
{
	FString Default = ImportFolder;
	if (Default.IsEmpty())
	{
		Default = AcbImportBridge::FindCueSheetFolder(Session.GetCueSheetName());
	}
	if (Default.IsEmpty())
	{
		Default = GetDefault<UAcbEditorSettings>()->LastCueSheetFolder;
	}
	if (Default.IsEmpty())
	{
		Default = TEXT("/Game");
	}
	TSharedRef<SDlgPickPath> Dialog = SNew(SDlgPickPath)
		.Title(FText::Format(LOCTEXT("PickCueSheetFolder", "Import {0} into folder"), FText::FromString(Session.GetCueSheetName())))
		.DefaultPath(FText::FromString(Default));
	if (Dialog->ShowModal() != EAppReturnType::Ok)
	{
		return false;
	}
	OutFolder = Dialog->GetPath().ToString();
	UAcbEditorSettings* Settings = GetMutableDefault<UAcbEditorSettings>();
	Settings->LastCueSheetFolder = OutFolder;
	Settings->SaveConfig();
	ImportFolder = OutFolder;
	return true;
}

void SAcbEditor::OnSaveClicked(bool bImport)
{
	if (!Session.IsOpen())
	{
		return;
	}
	StopPreview();
	const UAcbEditorSettings* Settings = GetDefault<UAcbEditorSettings>();
	if (Session.Doc().CueCount() == 0)
	{
		AddLog(TEXT("ERROR: the cue sheet has no cues yet."));
		return;
	}
	const TArray<FString> GameNames = Session.GetGameCueNames();
	if (GameNames.Num() > 0)
	{
		AddLog(TEXT("ERROR: the game has cues with these names, rename yours: ") + FString::Join(GameNames, TEXT(", ")));
		return;
	}
	const uint64 Estimate = Session.EstimateOutputAcbSize(*Settings);
	FString CueSheetFolder;
	if (bImport && Estimate > FAcbEditorSession::CriImportLimit)
	{
		const FText Message = FText::Format(LOCTEXT("TooBig",
			"The .acb will be about {0} GiB; the CriWare importer needs under 2 GiB.\n\nSave without importing?"),
			FText::AsNumber(double(Estimate) / double(1ull << 30)));
		if (FMessageDialog::Open(EAppMsgType::YesNo, Message) != EAppReturnType::Yes)
		{
			return;
		}
		bImport = false;
	}
	if (bImport)
	{
		if (ImportFolder.IsEmpty() && !PickCueSheetFolder(ImportFolder))
		{
			AddLog(TEXT("Import cancelled."));
			return;
		}
		CueSheetFolder = ImportFolder;
		AddLog(TEXT("Importing into ") + CueSheetFolder);
		if (UAcbEditorSettings::IsGameSheet(Session.GetCueSheetName()))
		{
			AddLog(FString::Printf(TEXT("warning: %s is the game's own cue sheet, so only one mod's copy of it works. New... makes a sheet of your own."), *Session.GetCueSheetName()));
		}
	}

	AddLog(TEXT("---- save"));
	const bool bStreamsWithoutAwb = Session.Doc().UsesStreamingAwb() && Session.Doc().StreamAwb() == nullptr;
	const FAcbSaveResult Result = Session.Save(*Settings);
	if (!Result.bOk)
	{
		AddLog(TEXT("ERROR: ") + Result.Error);
		Refresh();
		return;
	}
	if (!Result.Cleanup.IsEmpty())
	{
		AddLog(Result.Cleanup);
	}
	AddLog(TEXT("Saved ") + Result.AcbPath + (Result.AwbPath.IsEmpty() ? FString() : TEXT(" + ") + Result.AwbPath));
	if (bStreamsWithoutAwb)
	{
		AddLog(TEXT("warning: the .awb wasn't opened, so none was written. ")
			TEXT("Open the .acb with its .awb to save both."));
	}
	Refresh();

	bool bAwbCopied = false;
	if (!bImport && !Result.AwbPath.IsEmpty() && Settings->bCopyAwbToProject)
	{
		TArray<FString> CopyLog;
		bAwbCopied = AcbImportBridge::CopyAwbToProject(Result.AwbPath, Settings->AwbDirectory, CopyLog);
		for (const FString& Line : CopyLog)
		{
			AddLog(Line);
		}
	}

	if (bImport)
	{
		AcbImportBridge::FRequest Request;
		Request.AcbFile = Result.AcbPath;
		Request.PackagePath = CueSheetFolder;
		Request.ChunkId = ChunkId;
		Request.bHasStreamingAwb = !Result.AwbPath.IsEmpty();
		Request.AwbDirectory = Settings->AwbDirectory;
		Request.bStageAwbForPackaging = Settings->bAddAwbFolderToPackaging;
		Request.bSaveAssets = Settings->bSaveAssetsAfterImport;
		Request.bAwbAlreadyCopied = bAwbCopied;
		Request.bAssignSheetChunkToCues = Settings->bAssignSheetChunkToCues;
		Request.bUpdateDataTables = Settings->bUpdateDataTables;
		Request.bDeleteRemovedCueAssets = Settings->bDeleteRemovedCueAssets;
		Request.bDeleteRowsOfDeletedCues = Settings->bDeleteRowsOfDeletedCues;
		Request.RenamedCues = RenamedCues;
		Request.DeletedCues = DeletedCues;
		Request.TableRows = PendingRows;
		for (const TSharedPtr<FAcbCueRow>& Row : AllRows)
		{
			Request.CueNames.Add(Row->Name);
		}
		TArray<FString> ImportLog;
		FString Error;
		const bool bImported = AcbImportBridge::Import(Request, ImportLog, Error);
		for (const FString& Line : ImportLog)
		{
			AddLog(Line);
		}
		if (bImported)
		{
			ChunkId = 0;
			TArray<UPackage*> ToSave;
			LabelJukeboxPictures(ToSave);
			if (ToSave.Num() > 0 && Settings->bSaveAssetsAfterImport)
			{
				UEditorLoadingAndSavingUtils::SavePackages(ToSave, true);
			}
		}
		AddLog(bImported ? FString(TEXT("Import done.")) : FString(TEXT("ERROR: ")) + Error);
		if (bImported && Settings->bUpdateDataTables)
		{
			ClearPending();
		}
		LoadJukebox(FString(Jukebox.Cue));
	}
}

bool SAcbEditor::Report(bool bOk, const FString& Message)
{
	AddLog(bOk ? Message : TEXT("ERROR: ") + Message);
	if (bOk)
	{
		TimingCueId = MAX_uint32;
	}
	Refresh();
	RefreshSlots();
	return bOk;
}

void SAcbEditor::AddTrack()
{
	if (NewAudioFile.IsEmpty())
	{
		AddLog(TEXT("ERROR: pick the audio file first."));
		return;
	}
	UpdateGameCues();
	TArray<FAcbCueTemplate> Cues;
	for (int32 Index = 0; Index < CueTemplates.Num(); ++Index)
	{
		Cues.Add(*CueTemplates[Index]);
		Cues.Last().Template = GameCues.IsValidIndex(Index) ? GameCues[Index].Name : FString();
	}
	FString Message;
	TArray<FString> Names;
	if (Report(Session.AddTrack(NewAudioFile, Cues, FString(), bLoopNewTrack, Message, &Names), Message))
	{
		TMap<FString, FString> CueMap;
		for (int32 Index = 0; Index < CueTemplates.Num() && Index < Names.Num(); ++Index)
		{
			if (GameCues.IsValidIndex(Index) && GameCues[Index].bByName && !GameCues[Index].Name.IsEmpty())
			{
				CueMap.Add(GameCues[Index].Name, Names[Index]);
			}
		}
		for (const TSharedPtr<AcbTableRows::FPlannedRow>& Candidate : TableCandidates)
		{
			if (!Candidate->bEnabled || !Candidate->NewTable.IsValid())
			{
				continue;
			}
			AcbTableRows::FPlannedRow Row = *Candidate;
			AcbTableRows::SetCues(Row, CueMap);
			AcbTableRows::Merge(PendingRows, Row);
			AddLog(Row.bReplace
				? FString::Printf(TEXT("%s: %d row(s) get the new cue on Save."), *Row.TableName, Row.UsingRows.Num())
				: FString::Printf(TEXT("%s: a copy of row %s (%s -> %s) is added on Save."), *Row.TableName, *Row.TemplateRow.ToString(), *Row.From, *Row.To));
		}
		for (const TSharedPtr<AcbTableRows::FPlannedRow>& Candidate : TableCandidates)
		{
			Candidate->Values.Reset();
			Candidate->RowName.Reset();
		}
		NewAudioFile.Reset();
		ResetCueNames();
		UpdateGameCues();
		const TSharedPtr<FAcbCueRow>* AddedRow = Names.Num() > 0 ? VisibleRows.FindByPredicate([&Names](const TSharedPtr<FAcbCueRow>& Row) { return Row->Name == Names[0]; }) : nullptr;
		if (AddedRow)
		{
			ListView->SetSelection(*AddedRow);
			ListView->RequestScrollIntoView(*AddedRow);
		}
		LoadJukebox(Names.Num() > 0 ? Names[0] : FString());
	}
}

void SAcbEditor::RenameSelected()
{
	const TSharedPtr<FAcbCueRow> Row = GetFirstSelected();
	if (!Row.IsValid() || RenameTo.IsEmpty())
	{
		return;
	}
	const std::string NewName = FAcbEditorSession::ToUtf8(RenameTo.TrimStartAndEnd());
	const size_t Index = size_t(Row->Index);
	FString Error;
	const bool bOk = Session.Edit([&](AcbCore::AcbDocument& Doc) { Doc.RenameCue(Index, NewName); }, Error);
	if (bOk)
	{
		NoteRename(Row->Name, RenameTo.TrimStartAndEnd());
	}
	Report(bOk, bOk ? FString::Printf(TEXT("Renamed %s -> %s"), *Row->Name, *RenameTo) : Error);
}

void SAcbEditor::NoteRename(const FString& OldName, const FString& NewName)
{
	FString Original = OldName;
	for (const TPair<FString, FString>& Pair : RenamedCues)
	{
		if (Pair.Value == OldName)
		{
			Original = Pair.Key;
		}
	}
	RenamedCues.Remove(Original);
	if (Original != NewName)
	{
		RenamedCues.Add(Original, NewName);
	}
	AcbTableRows::RenameCue(PendingRows, OldName, NewName);
	LoadJukebox(NewName);
}

void SAcbEditor::NoteDelete(const FString& Name)
{
	FString Original = Name;
	for (const TPair<FString, FString>& Pair : RenamedCues)
	{
		if (Pair.Value == Name)
		{
			Original = Pair.Key;
		}
	}
	RenamedCues.Remove(Original);
	DeletedCues.AddUnique(Original);
	AcbTableRows::RenameCue(PendingRows, Name, FString());
	LoadJukebox(FString());
}

void SAcbEditor::ClearPending()
{
	RenamedCues.Reset();
	DeletedCues.Reset();
	PendingRows.Reset();
}

FText SAcbEditor::GetPendingText() const
{
	TArray<FString> Parts;
	if (PendingRows.Num() > 0) Parts.Add(FString::Printf(TEXT("%d DataTable row%s"), PendingRows.Num(), PendingRows.Num() == 1 ? TEXT("") : TEXT("s")));
	if (RenamedCues.Num() > 0) Parts.Add(FString::Printf(TEXT("%d rename%s"), RenamedCues.Num(), RenamedCues.Num() == 1 ? TEXT("") : TEXT("s")));
	if (DeletedCues.Num() > 0) Parts.Add(FString::Printf(TEXT("%d deletion%s"), DeletedCues.Num(), DeletedCues.Num() == 1 ? TEXT("") : TEXT("s")));
	return Parts.Num() == 0 || !GetDefault<UAcbEditorSettings>()->bUpdateDataTables
		? FText::GetEmpty()
		: FText::FromString(TEXT("On Save: ") + FString::Join(Parts, TEXT(", ")));
}

void SAcbEditor::SetCategoryOfSelected()
{
	const TArray<TSharedPtr<FAcbCueRow>> Selection = GetSelection();
	if (Selection.Num() == 0)
	{
		return;
	}
	if (SelectedCategory.IsEmpty())
	{
		AddLog(TEXT("ERROR: pick a category."));
		return;
	}
	const std::string Category = FAcbEditorSession::ToUtf8(SelectedCategory);
	TArray<size_t> Indices;
	for (const TSharedPtr<FAcbCueRow>& Row : Selection)
	{
		Indices.Add(size_t(Row->Index));
	}
	FString Error;
	const bool bOk = Session.Edit([&](AcbCore::AcbDocument& Doc)
	{
		for (size_t Index : Indices)
		{
			Doc.SetCueCategory(Index, Category);
		}
	}, Error);
	Report(bOk, bOk ? FString::Printf(TEXT("Category of %d cue(s): %s"), Selection.Num(), *SelectedCategory) : Error);
}

namespace AcbVolume
{
	constexpr float SliderMax = 4.f;
	constexpr float Max = 655.35f;

	uint16_t ToRaw(float Value)
	{
		return uint16_t(FMath::Clamp(FMath::RoundToInt(Value * 100.f), 0, 65535));
	}

	FString Format(const std::optional<uint16_t>& Volume)
	{
		return Volume ? FString::Printf(TEXT("%.2f"), double(*Volume) / 100.0) : FString(TEXT("none"));
	}
}

TSharedRef<SWidget> SAcbEditor::MakeVolumeSlider(bool bSlot)
{
	auto HasSelection = [this, bSlot]() { return GetSelection().Num() > 0 && (!bSlot || (GetSelection().Num() == 1 && SlotOptions.Num() > 0)); };
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.f)
		[
			SNew(SSpinBox<float>)
			.MinValue(0.f)
			.MaxValue(AcbVolume::Max)
			.MinSliderValue(0.f)
			.MaxSliderValue(AcbVolume::SliderMax)
			.Delta(0.01f)
			.MinFractionalDigits(2)
			.MaxFractionalDigits(2)
			.IsEnabled_Lambda(HasSelection)
			.Value_Lambda([this, bSlot]() { return bSlot ? SlotVolume : CueVolume; })
			.OnValueChanged_Lambda([this, bSlot](float V)
			{
				(bSlot ? SlotVolume : CueVolume) = V;
				UpdatePreviewGain();
			})
			.OnValueCommitted_Lambda([this, bSlot](float V, ETextCommit::Type)
			{
				(bSlot ? SlotVolume : CueVolume) = V;
				CommitVolume(bSlot);
			})
			.OnEndSliderMovement_Lambda([this, bSlot](float V)
			{
				(bSlot ? SlotVolume : CueVolume) = V;
				CommitVolume(bSlot);
			})
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(6, 0, 0, 0)
		[
			SNew(STextBlock)
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
			.Text_Lambda([this, bSlot]() { return (bSlot ? bHasSlotVolume : bHasCueVolume) ? FText::GetEmpty() : LOCTEXT("VolumeNone", "(none)"); })
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(4, 0, 0, 0)
		[
			SNew(SButton).Text(LOCTEXT("ClearVolume", "x"))
			.ToolTipText(bSlot ? LOCTEXT("ClearSlotVolumeTip", "Remove this track's volume.") : LOCTEXT("ClearCueVolumeTip", "Remove the selected cues' volume."))
			.IsEnabled_Lambda([this, bSlot, HasSelection]() { return HasSelection() && (bSlot ? bHasSlotVolume : bHasCueVolume); })
			.OnClicked_Lambda([this, bSlot]() { SetVolume(bSlot, TOptional<float>()); return FReply::Handled(); })
		];
}

void SAcbEditor::CommitVolume(bool bSlot)
{
	const float Value = bSlot ? SlotVolume : CueVolume;
	const bool bHas = bSlot ? bHasSlotVolume : bHasCueVolume;
	const double Now = FPlatformTime::Seconds();
	const uint32 Key = (bSlot ? 0x80000000u : 0u) | AcbVolume::ToRaw(Value);
	if (Key == LastVolumeCommit && Now - LastVolumeCommitTime < 0.5)
	{
		return;
	}
	LastVolumeCommit = Key;
	LastVolumeCommitTime = Now;
	const TSharedPtr<FAcbCueRow> Row = GetFirstSelected();
	if (!Row.IsValid() || !Session.IsOpen())
	{
		return;
	}
	if (GetSelection().Num() == 1)
	{
		try
		{
			const AcbCore::AcbDocument& Doc = Session.Doc();
			const std::optional<uint16_t> Current = bSlot ? Doc.SlotVolume(size_t(Row->Index), size_t(SelectedSlot)) : Doc.CueVolume(size_t(Row->Index));
			if (Current ? *Current == AcbVolume::ToRaw(Value) : (!bHas && AcbVolume::ToRaw(Value) == 100))
			{
				return;
			}
		}
		catch (const std::exception&)
		{
		}
	}
	SetVolume(bSlot, Value);
}

void SAcbEditor::SetVolume(bool bSlot, TOptional<float> Value)
{
	const TArray<TSharedPtr<FAcbCueRow>> Selection = GetSelection();
	if (Selection.Num() == 0)
	{
		return;
	}
	if (bSlot && Selection.Num() != 1)
	{
		AddLog(TEXT("ERROR: select one cue to set a track's volume."));
		return;
	}
	std::optional<uint16_t> Volume;
	if (Value.IsSet())
	{
		Volume = AcbVolume::ToRaw(Value.GetValue());
	}
	TArray<size_t> Indices;
	for (const TSharedPtr<FAcbCueRow>& Row : Selection)
	{
		Indices.Add(size_t(Row->Index));
	}
	const size_t Slot = size_t(SelectedSlot);
	FString Error;
	const bool bOk = Session.Edit([&](AcbCore::AcbDocument& Doc)
	{
		for (size_t Index : Indices)
		{
			if (bSlot)
			{
				Doc.SetSlotVolume(Index, Slot, Volume);
			}
			else
			{
				Doc.SetCueVolume(Index, Volume);
			}
		}
	}, Error);
	const FString Shown = AcbVolume::Format(Volume);
	Report(bOk, bOk
		? (bSlot ? FString::Printf(TEXT("Volume of %s, track %d: %s"), *Selection[0]->Name, SelectedSlot, *Shown)
			: FString::Printf(TEXT("Volume of %d cue(s): %s"), Selection.Num(), *Shown))
		: Error);
	LoadVolumes();
	UpdatePreviewGain();
}

void SAcbEditor::LoadVolumes()
{
	CueVolume = 1.f;
	SlotVolume = 1.f;
	bHasCueVolume = false;
	bHasSlotVolume = false;
	const TSharedPtr<FAcbCueRow> Row = GetFirstSelected();
	if (!Row.IsValid() || !Session.IsOpen())
	{
		return;
	}
	const AcbCore::AcbDocument& Doc = Session.Doc();
	if (size_t(Row->Index) >= Doc.CueCount())
	{
		return;
	}
	try
	{
		if (const std::optional<uint16_t> Cue = Doc.CueVolume(size_t(Row->Index)))
		{
			CueVolume = float(*Cue) / 100.f;
			bHasCueVolume = true;
		}
		if (SlotOptions.Num() > 0)
		{
			if (const std::optional<uint16_t> Track = Doc.SlotVolume(size_t(Row->Index), size_t(SelectedSlot)))
			{
				SlotVolume = float(*Track) / 100.f;
				bHasSlotVolume = true;
			}
		}
	}
	catch (const std::exception&)
	{
	}
}

void SAcbEditor::UpdatePreviewGain()
{
	const TSharedPtr<FAcbCueRow> Row = GetFirstSelected();
	if (Preview.IsValid() && Preview->IsPlaying() && Row.IsValid() && Row->Index == PreviewCueIndex && SelectedSlot == PreviewSlot)
	{
		Preview->SetGain(CueVolume * SlotVolume);
	}
}

float SAcbEditor::GetPreviewGain(int32 CueIndex, int32 Slot) const
{
	try
	{
		const AcbCore::AcbDocument& Doc = Session.Doc();
		const std::optional<uint16_t> Cue = Doc.CueVolume(size_t(CueIndex));
		const std::optional<uint16_t> Track = Doc.SlotVolume(size_t(CueIndex), size_t(Slot));
		return (Cue ? float(*Cue) / 100.f : 1.f) * (Track ? float(*Track) / 100.f : 1.f);
	}
	catch (const std::exception&)
	{
		return 1.f;
	}
}

void SAcbEditor::CopySelected()
{
	const TSharedPtr<FAcbCueRow> Row = GetFirstSelected();
	if (!Row.IsValid())
	{
		return;
	}
	const std::string NewName = FAcbEditorSession::ToUtf8(CopyTo.TrimStartAndEnd());
	const size_t Index = size_t(Row->Index);
	uint32_t NewId = 0;
	FString Error;
	const bool bOk = Session.Edit([&](AcbCore::AcbDocument& Doc) { NewId = Doc.CopyCue(Index, NewName); }, Error);
	Report(bOk, bOk ? FString::Printf(TEXT("Copied %s (new cue id %u)"), *Row->Name, NewId) : Error);
}

void SAcbEditor::DeleteSelected()
{
	const TArray<TSharedPtr<FAcbCueRow>> Selection = GetSelection();
	if (Selection.Num() == 0)
	{
		return;
	}
	const FText Message = FText::Format(LOCTEXT("ConfirmDelete",
		"Delete {0} cue(s)? On save, their assets, unused audio and empty rows are removed."), Selection.Num());
	if (FMessageDialog::Open(EAppMsgType::YesNo, Message) != EAppReturnType::Yes)
	{
		return;
	}
	std::vector<size_t> Indices;
	TArray<FString> Names;
	for (const TSharedPtr<FAcbCueRow>& Row : Selection)
	{
		Indices.push_back(size_t(Row->Index));
		Names.Add(Row->Name);
	}
	FString Error;
	const bool bOk = Session.Edit([&](AcbCore::AcbDocument& Doc) { Doc.DeleteCues(Indices); }, Error);
	if (bOk)
	{
		for (const FString& Name : Names)
		{
			NoteDelete(Name);
		}
	}
	Report(bOk, bOk ? TEXT("Deleted ") + FString::Join(Names, TEXT(", ")) : Error);
}

void SAcbEditor::SetAudioSourceFromSelection()
{
	if (const TSharedPtr<FAcbCueRow> Row = GetFirstSelected())
	{
		AudioSourceName = Row->Name;
		if (FromSourceName.IsEmpty())
		{
			FromSourceName = Row->Name + TEXT("_2");
		}
	}
}

void SAcbEditor::AddCueFromSource()
{
	const int32 Source = Session.FindCue(AudioSourceName.TrimStartAndEnd());
	if (Source == INDEX_NONE)
	{
		AddLog(TEXT("ERROR: set the audio source to an existing cue first."));
		return;
	}
	FString Message;
	if (Report(Session.AddCueFromAudio(Source, FromSourceName, FromSourceCategory, Message), Message))
	{
		FromSourceName.Reset();
	}
}

void SAcbEditor::PointSelectedAtSource()
{
	const int32 Source = Session.FindCue(AudioSourceName.TrimStartAndEnd());
	if (Source == INDEX_NONE)
	{
		AddLog(TEXT("ERROR: set the audio source to an existing cue first."));
		return;
	}
	TArray<int32> Targets;
	for (const TSharedPtr<FAcbCueRow>& Row : GetSelection())
	{
		Targets.Add(Row->Index);
	}
	FString Message;
	Report(Session.PointCuesAtAudio(Targets, Source, Message), Message);
}

void SAcbEditor::AddVariations()
{
	const TSharedPtr<FAcbCueRow> Row = GetFirstSelected();
	TArray<FString> Files;
	if (!Row.IsValid() || !PickFiles(TEXT("Track audio"), AcbEditorText::AudioFilter, true,
		GetDefault<UAcbEditorSettings>()->LastAudioFolder, Files) || Files.Num() == 0)
	{
		return;
	}
	RememberFolder(Files[0]);
	const int32 PlayMode = Row->NumWaveforms <= 1 ? int32(SelectedPlayMode) : INDEX_NONE;
	FString Message;
	Report(Session.AddVariations(Row->Index, Files, PlayMode, Message), Message);
}

void SAcbEditor::ReplaceVariation()
{
	const TSharedPtr<FAcbCueRow> Row = GetFirstSelected();
	TArray<FString> Files;
	if (!Row.IsValid() || !PickFiles(TEXT("Replacement audio"), AcbEditorText::AudioFilter, false,
		GetDefault<UAcbEditorSettings>()->LastAudioFolder, Files) || Files.Num() == 0)
	{
		return;
	}
	RememberFolder(Files[0]);
	FString Message;
	Report(Session.ReplaceVariation(Row->Index, SelectedSlot, Files[0], Message), Message);
}

void SAcbEditor::RemoveVariation()
{
	if (const TSharedPtr<FAcbCueRow> Row = GetFirstSelected())
	{
		FString Message;
		Report(Session.RemoveVariation(Row->Index, SelectedSlot, Message), Message);
	}
}

void SAcbEditor::ApplyPlayMode()
{
	if (const TSharedPtr<FAcbCueRow> Row = GetFirstSelected())
	{
		FString Message;
		Report(Session.SetPlayMode(Row->Index, SelectedPlayMode, Message), Message);
	}
}

void SAcbEditor::MergeNow()
{
	FString Error;
	const bool bOk = Session.Edit([](AcbCore::AcbDocument& Doc) { Doc.MergeAwbIntoAcb(); }, Error);
	Report(bOk, bOk ? FString(TEXT("Merged the streaming AWB into the ACB (Save to write it).")) : Error);
}

void SAcbEditor::RefreshCategories()
{
	CategoryOptions.Reset();
	CategoryOptions.Add(MakeShared<FString>(AcbEditorText::DefaultCategory));
	for (const FString& Category : Session.GetCategories())
	{
		CategoryOptions.Add(MakeShared<FString>(Category));
	}
	FromSourceCategory.Reset();
	for (const TWeakPtr<STextComboBox>& Weak : CategoryCombos)
	{
		if (const TSharedPtr<STextComboBox> Combo = Weak.Pin())
		{
			Combo->RefreshOptions();
			Combo->SetSelectedItem(CategoryOptions[0]);
		}
	}
	CategoryCombos.RemoveAll([](const TWeakPtr<STextComboBox>& Weak) { return !Weak.IsValid(); });
	for (const TSharedPtr<FAcbCueTemplate>& Template : CueTemplates)
	{
		if (!Session.GetCategories().Contains(Template->Category))
		{
			Template->Category.Reset();
		}
	}
	RebuildCueRows();
}

void SAcbEditor::RefreshSlots()
{
	SlotOptions.Reset();
	if (const TSharedPtr<FAcbCueRow> Row = GetFirstSelected())
	{
		for (const FString& Line : Session.DescribeSlots(Row->Index))
		{
			SlotOptions.Add(MakeShared<FString>(Line));
		}
	}
	SelectedSlot = FMath::Clamp(SelectedSlot, 0, FMath::Max(0, SlotOptions.Num() - 1));
	if (SlotCombo.IsValid())
	{
		SlotCombo->RefreshOptions();
		if (SlotOptions.Num() > 0)
		{
			SlotCombo->SetSelectedItem(SlotOptions[SelectedSlot]);
		}
		else
		{
			SlotCombo->ClearSelection();
		}
	}
	LoadTiming(false);
	LoadVolumes();
}

FString SAcbEditor::FormatTimingValue(double Samples) const
{
	if (bTimingSamples || CachedTiming.SamplingRate <= 0)
	{
		return FString::Printf(TEXT("%lld"), int64(FMath::RoundToDouble(Samples)));
	}
	return FString::Printf(TEXT("%.3f"), Samples / double(CachedTiming.SamplingRate));
}

bool SAcbEditor::ParseTimingValue(const FString& InText, double& OutSamples) const
{
	const FString Text = InText.TrimStartAndEnd();
	if (Text.IsEmpty())
	{
		return false;
	}
	if (bTimingSamples)
	{
		if (!Text.IsNumeric() || Text.Contains(TEXT(".")) || Text.StartsWith(TEXT("-")))
		{
			return false;
		}
		OutSamples = double(FCString::Atoi64(*Text));
		return true;
	}
	double Seconds = 0.0;
	TArray<FString> Parts;
	Text.ParseIntoArray(Parts, TEXT(":"), false);
	if (Parts.Num() < 1 || Parts.Num() > 3)
	{
		return false;
	}
	for (const FString& Part : Parts)
	{
		if (Part.IsEmpty() || !Part.IsNumeric() || Part.StartsWith(TEXT("-")))
		{
			return false;
		}
		Seconds = Seconds * 60.0 + FCString::Atod(*Part);
	}
	OutSamples = Seconds * double(FMath::Max(CachedTiming.SamplingRate, 1));
	return true;
}

void SAcbEditor::LoadTiming(bool bForce)
{
	const TSharedPtr<FAcbCueRow> Row = GetSelection().Num() == 1 ? GetFirstSelected() : nullptr;
	const uint32 CueId = Row.IsValid() ? Row->Id : MAX_uint32;
	if (!bForce && CueId == TimingCueId && SelectedSlot == TimingSlot)
	{
		return;
	}
	TimingCueId = CueId;
	TimingSlot = SelectedSlot;
	CachedTiming = Row.IsValid() ? Session.GetSlotTiming(Row->Index, SelectedSlot) : FAcbSlotTiming();
	const FAcbSlotTiming& T = CachedTiming;
	if (!T.bValid)
	{
		TimingStart.Reset();
		TimingLoopStart.Reset();
		TimingLoopEnd.Reset();
		bTimingLoop = false;
		LoadPeaks();
		return;
	}
	const double Rate = double(FMath::Max(T.SamplingRate, 1));
	TimingStart = T.bHasStart ? FormatTimingValue(double(T.StartMs) * Rate / 1000.0) : FString();
	if (!bTimingSamples && T.bHasStart)
	{
		TimingStart = FString::Printf(TEXT("%.3f"), double(T.StartMs) / 1000.0);
	}
	bTimingLoop = T.bLoop;
	TimingLoopStart = FormatTimingValue(double(T.bWaveformLoops ? T.LoopStart : 0));
	TimingLoopEnd = FormatTimingValue(double(T.bWaveformLoops ? T.LoopEnd : T.NumSamples));
	LoadPeaks();
}

void SAcbEditor::SetTimingUnits(bool bSamples)
{
	if (bSamples == bTimingSamples)
	{
		return;
	}
	const FAcbSlotTiming& T = CachedTiming;
	auto Convert = [this, bSamples, &T](FString& Field, int64 Current)
	{
		double Samples = 0.0;
		const bool bUnchanged = Field.TrimStartAndEnd() == FormatTimingValue(double(Current));
		const bool bParsed = ParseTimingValue(Field, Samples);
		if (bParsed)
		{
			const bool bOld = bTimingSamples;
			bTimingSamples = bSamples;
			Field = FormatTimingValue(bUnchanged ? double(Current) : FMath::Min(Samples, double(T.NumSamples)));
			bTimingSamples = bOld;
		}
	};
	Convert(TimingStart, int64(FMath::RoundToDouble(double(T.StartMs) * double(T.SamplingRate) / 1000.0)));
	Convert(TimingLoopStart, T.bWaveformLoops ? T.LoopStart : 0);
	Convert(TimingLoopEnd, T.bWaveformLoops ? T.LoopEnd : T.NumSamples);
	bTimingSamples = bSamples;
}

bool SAcbEditor::ParseTimingFields(TOptional<int64>& OutStartMs, int64& OutLoopStart, int64& OutLoopEnd)
{
	const FAcbSlotTiming& T = CachedTiming;
	const double Rate = double(FMath::Max(T.SamplingRate, 1));
	OutStartMs.Reset();
	if (!TimingStart.TrimStartAndEnd().IsEmpty())
	{
		double Samples = 0.0;
		if (!ParseTimingValue(TimingStart, Samples))
		{
			AddLog(TEXT("ERROR: Start at: '") + TimingStart + (bTimingSamples ? TEXT("' is not a sample count.") : TEXT("' is not a time (seconds or m:ss.sss).")));
			return false;
		}
		OutStartMs = int64(FMath::RoundToDouble(Samples * 1000.0 / Rate));
	}
	OutLoopStart = 0;
	OutLoopEnd = 0;
	if (bTimingLoop)
	{
		double Start = 0.0;
		double End = 0.0;
		if (!ParseTimingValue(TimingLoopStart, Start) || !ParseTimingValue(TimingLoopEnd, End))
		{
			AddLog(TEXT("ERROR: loop start and end must both be set (") + FString(bTimingSamples ? TEXT("samples") : TEXT("seconds or m:ss.sss")) + TEXT(")."));
			return false;
		}
		// The fields show milliseconds: a value that wasn't changed stays exact, and one rounded past the end is the end.
		const int64 Total = int64(T.NumSamples);
		auto ToSample = [this, Total, Rate](const FString& Field, double Samples, int64 Current)
		{
			if (Field.TrimStartAndEnd() == FormatTimingValue(double(Current)))
			{
				return Current;
			}
			const int64 Sample = int64(FMath::RoundToDouble(Samples));
			const bool bRoundedPast = !bTimingSamples && Sample > Total && double(Sample - Total) <= Rate / 1000.0;
			return bRoundedPast ? Total : Sample;
		};
		OutLoopStart = ToSample(TimingLoopStart, Start, T.bWaveformLoops ? int64(T.LoopStart) : int64(0));
		OutLoopEnd = ToSample(TimingLoopEnd, End, T.bWaveformLoops ? int64(T.LoopEnd) : Total);
	}
	return true;
}

void SAcbEditor::ApplyTiming()
{
	const TSharedPtr<FAcbCueRow> Row = GetFirstSelected();
	if (!Row.IsValid() || !CachedTiming.bValid || GetSelection().Num() != 1)
	{
		AddLog(TEXT("ERROR: select one cue and a track."));
		return;
	}
	TOptional<int64> StartMs;
	int64 LoopStart = 0;
	int64 LoopEnd = 0;
	if (!ParseTimingFields(StartMs, LoopStart, LoopEnd))
	{
		return;
	}
	FString Message;
	Report(Session.SetSlotTiming(Row->Index, SelectedSlot, StartMs, bTimingLoop, LoopStart, LoopEnd, Message), Message);
}

bool SAcbEditor::TimingFieldsMatch(const FAcbSlotTiming& T) const
{
	const double Rate = double(FMath::Max(T.SamplingRate, 1));
	FString Start;
	if (T.bHasStart)
	{
		Start = bTimingSamples ? FormatTimingValue(double(T.StartMs) * Rate / 1000.0) : FString::Printf(TEXT("%.3f"), double(T.StartMs) / 1000.0);
	}
	if (TimingStart.TrimStartAndEnd() != Start || bTimingLoop != T.bLoop)
	{
		return false;
	}
	return !bTimingLoop
		|| (TimingLoopStart.TrimStartAndEnd() == FormatTimingValue(double(T.bWaveformLoops ? T.LoopStart : 0))
			&& TimingLoopEnd.TrimStartAndEnd() == FormatTimingValue(double(T.bWaveformLoops ? T.LoopEnd : T.NumSamples)));
}

void SAcbEditor::PreviewCue(bool bNearLoopEnd, int64 FromFrame)
{
	const TSharedPtr<FAcbCueRow> Row = GetFirstSelected();
	if (!Row.IsValid() || GetSelection().Num() != 1)
	{
		AddLog(TEXT("ERROR: select one cue to play."));
		return;
	}
	const FString CueName = Row->Name;
	const int32 CueIndex = Row->Index;
	const int32 Slot = SelectedSlot;

	if (CachedTiming.bValid && !TimingFieldsMatch(CachedTiming))
	{
		TOptional<int64> StartMs;
		int64 LoopStart = 0;
		int64 LoopEnd = 0;
		if (!ParseTimingFields(StartMs, LoopStart, LoopEnd))
		{
			return;
		}
		FString Message;
		if (!Report(Session.SetSlotTiming(CueIndex, Slot, StartMs, bTimingLoop, LoopStart, LoopEnd, Message), Message))
		{
			return;
		}
	}

	const FAcbSlotTiming T = Session.GetSlotTiming(CueIndex, Slot);
	if (!T.bValid)
	{
		AddLog(FString::Printf(TEXT("ERROR: could not read the audio of %s, track %d."), *CueName, Slot));
		return;
	}
	const int64 Rate = FMath::Max(T.SamplingRate, 1);
	int64 StartFrame = T.bHasStart ? T.StartMs * Rate / 1000 : 0;
	if (bNearLoopEnd)
	{
		if (!T.bLoop || !T.bWaveformLoops)
		{
			AddLog(TEXT("ERROR: this track doesn't loop."));
			return;
		}
		StartFrame = FMath::Max<int64>(0, T.LoopEnd - 4 * Rate);
	}
	if (FromFrame >= 0)
	{
		StartFrame = FMath::Clamp<int64>(FromFrame, 0, T.NumSamples);
	}

	if (!Preview.IsValid())
	{
		Preview = MakeShared<FAcbPreviewPlayer>();
	}
	Preview->Stop();
	FString Wav;
	FString Error;
	if (!Session.DecodeSlotAudio(CueIndex, Slot, Wav, Error)
		|| !Preview->Play(Wav, StartFrame, T.bLoop && T.bWaveformLoops, T.LoopStart, T.LoopEnd, GetPreviewGain(CueIndex, Slot), Error))
	{
		AddLog(TEXT("ERROR: ") + Error);
		return;
	}
	PreviewCueIndex = CueIndex;
	PreviewSlot = Slot;
	if (Peaks.Num() == 0 || PeaksCueId != Row->Id || PeaksSlot != Slot)
	{
		Preview->GetPeaks(2048, Peaks);
		PeaksCueId = Row->Id;
		PeaksSlot = Slot;
	}
	AddLog(FString::Printf(TEXT("Playing %s, track %d, from %.3fs%s."), *CueName, Slot, double(StartFrame) / double(Rate),
		bNearLoopEnd ? TEXT(" (4 s before the loop end)") : (T.bLoop && T.bWaveformLoops ? TEXT(", looping") : TEXT(""))));
}

void SAcbEditor::SeekPreview(int64 Frame)
{
	const TSharedPtr<FAcbCueRow> Row = GetFirstSelected();
	if (Row.IsValid() && Preview.IsValid() && Preview->IsPlaying() && Row->Index == PreviewCueIndex && SelectedSlot == PreviewSlot && TimingFieldsMatch(CachedTiming))
	{
		Preview->Seek(Frame);
		return;
	}
	PreviewCue(false, Frame);
}

int64 SAcbEditor::GetTimelinePosition() const
{
	const TSharedPtr<FAcbCueRow> Row = GetFirstSelected();
	if (!Row.IsValid() || !Preview.IsValid() || !Preview->IsPlaying() || Row->Index != PreviewCueIndex || SelectedSlot != PreviewSlot)
	{
		return -1;
	}
	return Preview->GetPositionFrames();
}

int64 SAcbEditor::ParseTimingField(const FString& Text) const
{
	double Samples = 0.0;
	return CachedTiming.bValid && ParseTimingValue(Text, Samples) ? int64(FMath::RoundToDouble(Samples)) : int64(-1);
}

void SAcbEditor::SetTimingMarker(EAcbTimelineMarker Marker, int64 Frame)
{
	if (!CachedTiming.bValid || Frame < 0)
	{
		return;
	}
	Frame = FMath::Clamp<int64>(Frame, 0, CachedTiming.NumSamples);
	switch (Marker)
	{
	case EAcbTimelineMarker::Start:
		if (CachedTiming.bCanSetStart)
		{
			TimingStart = FormatTimingValue(double(Frame));
		}
		break;
	case EAcbTimelineMarker::LoopStart:
		if (!bTimingLoop || ParseTimingField(TimingLoopEnd) <= Frame)
		{
			TimingLoopEnd = FormatTimingValue(double(CachedTiming.NumSamples));
		}
		bTimingLoop = true;
		TimingLoopStart = FormatTimingValue(double(Frame));
		break;
	case EAcbTimelineMarker::LoopEnd:
		if (!bTimingLoop || ParseTimingField(TimingLoopStart) < 0 || ParseTimingField(TimingLoopStart) >= Frame)
		{
			TimingLoopStart = FormatTimingValue(0.0);
		}
		bTimingLoop = true;
		TimingLoopEnd = FormatTimingValue(double(Frame));
		break;
	default:
		break;
	}
}

void SAcbEditor::LoadPeaks()
{
	const TSharedPtr<FAcbCueRow> Row = GetSelection().Num() == 1 ? GetFirstSelected() : nullptr;
	const uint32 CueId = Row.IsValid() ? Row->Id : MAX_uint32;
	if (CueId == PeaksCueId && SelectedSlot == PeaksSlot)
	{
		return;
	}
	Peaks.Reset();
	PeaksCueId = CueId;
	PeaksSlot = SelectedSlot;
	FString Wav;
	FString Error;
	if (Row.IsValid() && CachedTiming.bValid && Session.DecodeSlotAudio(Row->Index, SelectedSlot, Wav, Error, true))
	{
		FAcbPreviewPlayer::ReadPeaks(Wav, 2048, Peaks);
	}
}

void SAcbEditor::StopPreview()
{
	if (Preview.IsValid())
	{
		Preview->Stop();
	}
}

FText SAcbEditor::GetPreviewText() const
{
	const int64 Position = Preview.IsValid() ? Preview->GetPositionMs() : -1;
	if (Position < 0)
	{
		return FAcbEditorSession::GetVGAudioCli().IsEmpty() ? LOCTEXT("PreviewUnavailable", "VGAudioCli.exe not found") : FText::GetEmpty();
	}
	return FText::FromString(FString::Printf(TEXT("%d:%06.3f"), int32(Position / 60000), double(Position % 60000) / 1000.0));
}

void SAcbEditor::Refresh()
{
	TArray<int32> SelectedIds;
	for (const TSharedPtr<FAcbCueRow>& Row : GetSelection())
	{
		SelectedIds.Add(int32(Row->Id));
	}
	AllRows = Session.BuildRows();
	UpdateSizeEstimate();
	ApplyFilter();
	if (ListView.IsValid())
	{
		for (const TSharedPtr<FAcbCueRow>& Row : VisibleRows)
		{
			if (SelectedIds.Contains(int32(Row->Id)))
			{
				ListView->SetItemSelection(Row, true, ESelectInfo::Direct);
			}
		}
	}
}

void SAcbEditor::ApplyFilter()
{
	VisibleRows.Reset();
	for (const TSharedPtr<FAcbCueRow>& Row : AllRows)
	{
		if (FilterText.IsEmpty() || Row->Name.Contains(FilterText) || Row->Categories.Contains(FilterText)
			|| FString::Printf(TEXT("%u"), Row->Id) == FilterText)
		{
			VisibleRows.Add(Row);
		}
	}
	if (ListView.IsValid())
	{
		ListView->RequestListRefresh();
	}
}

TSharedRef<ITableRow> SAcbEditor::OnGenerateRow(TSharedPtr<FAcbCueRow> Item, const TSharedRef<STableViewBase>& Owner)
{
	return SNew(SAcbCueTableRow, Owner).Item(Item);
}

void SAcbEditor::OnSelectionChanged(TSharedPtr<FAcbCueRow> Item, ESelectInfo::Type)
{
	const uint32 NewId = Item.IsValid() ? Item->Id : MAX_uint32;
	if (NewId != SelectedCueId)
	{
		SelectedCueId = NewId;
		if (Item.IsValid())
		{
			RenameTo = Item->Name;
			CopyTo = Item->Name + TEXT("_copy");
			SelectedCategory = Item->Categories;
			if (SelectedCategoryCombo.IsValid())
			{
				const TSharedPtr<FString>* Match = CategoryOptions.FindByPredicate([this](const TSharedPtr<FString>& Option) { return *Option == SelectedCategory; });
				SelectedCategoryCombo->SetSelectedItem(Match ? *Match : CategoryOptions[0]);
			}
		}
		SelectedSlot = 0;
	}
	const FString CueName = Item.IsValid() ? Item->Name : FString();
	if (CueName.IsEmpty() || CueName != Jukebox.Cue)
	{
		LoadJukebox(CueName);
	}
	RefreshSlots();
}

TArray<TSharedPtr<FAcbCueRow>> SAcbEditor::GetSelection() const
{
	return ListView.IsValid() ? ListView->GetSelectedItems() : TArray<TSharedPtr<FAcbCueRow>>();
}

TSharedPtr<FAcbCueRow> SAcbEditor::GetFirstSelected() const
{
	const TArray<TSharedPtr<FAcbCueRow>> Selection = GetSelection();
	return Selection.Num() > 0 ? Selection[0] : TSharedPtr<FAcbCueRow>();
}

void SAcbEditor::UpdateSizeEstimate()
{
	CachedEstimate = Session.IsOpen() ? Session.EstimateOutputAcbSize(*GetDefault<UAcbEditorSettings>()) : 0;
}

void SAcbEditor::OnSettingsChanged(UObject*, FPropertyChangedEvent&)
{
	UpdateSizeEstimate();
	RefreshPresets();
}

FText SAcbEditor::GetSizeText() const
{
	if (!Session.IsOpen())
	{
		return FText::GetEmpty();
	}
	return FText::FromString(FString::Printf(TEXT("Saved .acb ~ %.2f GiB (import limit 2.00)"), double(CachedEstimate) / double(1ull << 30)));
}

FSlateColor SAcbEditor::GetSizeColor() const
{
	if (!Session.IsOpen())
	{
		return FSlateColor::UseForeground();
	}
	if (CachedEstimate > FAcbEditorSession::CriImportLimit)
	{
		return FSlateColor(FLinearColor(1.f, 0.25f, 0.2f));
	}
	if (CachedEstimate > FAcbEditorSession::CriImportLimit / 100 * 95)
	{
		return FSlateColor(FLinearColor(1.f, 0.75f, 0.2f));
	}
	return FSlateColor::UseForeground();
}

void SAcbEditor::AddLogLines(const TArray<FString>& Lines)
{
	for (const FString& Line : Lines)
	{
		AddLog(Line);
	}
}

void SAcbEditor::AddLog(const FString& Line)
{
	UE_LOG(LogAEWAcbEditor, Log, TEXT("%s"), *Line);
	LogText += Line + TEXT("\n");
}

#undef LOCTEXT_NAMESPACE
