#include "SChunkNamesPanel.h"
#include "AEWModdingSettings.h"
#include "AEWPackaging.h"
#include "AEWStandalone.h"
#include "AEWToolUI.h"
#include "AssetRegistryModule.h"
#include "Engine/PrimaryAssetLabel.h"
#include "FileHelpers.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"
#include "DesktopPlatformModule.h"
#include "IDesktopPlatform.h"
#include "Framework/Application/SlateApplication.h"

#define LOCTEXT_NAMESPACE "AEWChunkNames"

const FName SChunkNamesPanel::TabName(TEXT("AEWChunkNames"));

namespace ChunkNameColumns
{
	static const FName Chunk(TEXT("Chunk"));
	static const FName Name(TEXT("Name"));
	static const FName Zip(TEXT("Zip"));
	static const FName Assets(TEXT("Assets"));
	static const FName Cook(TEXT("Cook"));
}

static bool IsCooked(const UPrimaryAssetLabel* Label)
{
	return Label && Label->Rules.CookRule != EPrimaryAssetCookRule::NeverCook && Label->Rules.CookRule != EPrimaryAssetCookRule::DevelopmentCook;
}

static ECheckBoxState ChunkCookState(const FChunkNameItem& I)
{
	int32 On = 0;
	int32 All = 0;
	for (const TWeakObjectPtr<UPrimaryAssetLabel>& L : I.LabelObjects)
	{
		if (L.IsValid())
		{
			++All;
			On += IsCooked(L.Get()) ? 1 : 0;
		}
	}
	return On == 0 ? ECheckBoxState::Unchecked : (On == All ? ECheckBoxState::Checked : ECheckBoxState::Undetermined);
}

static void SetCooked(const TArray<UPrimaryAssetLabel*>& Labels, bool bCook)
{
	TArray<UPackage*> ToSave;
	for (UPrimaryAssetLabel* Label : Labels)
	{
		if (!Label || IsCooked(Label) == bCook)
		{
			continue;
		}
		Label->Modify();
		Label->Rules.CookRule = bCook ? EPrimaryAssetCookRule::AlwaysCook : EPrimaryAssetCookRule::DevelopmentCook;
		Label->MarkPackageDirty();
		ToSave.AddUnique(Label->GetOutermost());
	}
	if (ToSave.Num() > 0)
	{
		UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
	}
}

static void SetChunkCooked(const FChunkNameItem& I, bool bCook)
{
	TArray<UPrimaryAssetLabel*> Labels;
	for (const TWeakObjectPtr<UPrimaryAssetLabel>& L : I.LabelObjects)
	{
		if (L.IsValid())
		{
			Labels.Add(L.Get());
		}
	}
	SetCooked(Labels, bCook);
}

static FString EffectiveZip(const FChunkNameItem& I)
{
	if (!I.Zip.TrimStartAndEnd().IsEmpty())
	{
		return AEWPackaging::CleanModName(I.Zip);
	}
	if (!I.Name.TrimStartAndEnd().IsEmpty())
	{
		return AEWPackaging::CleanModName(I.Name);
	}
	return FString::Printf(TEXT("pakchunk%d"), I.Chunk);
}

static FString EffectiveFile(const FChunkNameItem& I)
{
	const FString Name = AEWPackaging::CleanModName(I.Name);
	if (Name.IsEmpty())
	{
		return FString::Printf(TEXT("pakchunk%d-WindowsNoEditor"), I.Chunk);
	}
	return Name.EndsWith(TEXT("_P")) ? Name : Name + TEXT("_P");
}

class SChunkNameRow : public SMultiColumnTableRow<TSharedPtr<FChunkNameItem>>
{
public:
	SLATE_BEGIN_ARGS(SChunkNameRow) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& Owner, TSharedPtr<FChunkNameItem> InItem)
	{
		Item = InItem;
		SMultiColumnTableRow<TSharedPtr<FChunkNameItem>>::Construct(FSuperRowType::FArguments(), Owner);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& Column) override
	{
		TSharedPtr<FChunkNameItem> I = Item;
		if (Column == ChunkNameColumns::Cook)
		{
			return SNew(SCheckBox)
				.ToolTipText(LOCTEXT("CookColumnTip", "Cook and package this chunk."))
				.IsChecked_Lambda([I]() { return ChunkCookState(*I); })
				.OnCheckStateChanged_Lambda([I](ECheckBoxState State) { SetChunkCooked(*I, State == ECheckBoxState::Checked); });
		}
		if (Column == ChunkNameColumns::Chunk)
		{
			return SNew(STextBlock).Text(FText::FromString(FString::Printf(TEXT("pakchunk%d"), I->Chunk)));
		}
		if (Column == ChunkNameColumns::Name)
		{
			return SNew(STextBlock)
				.Text_Lambda([I]() { return FText::FromString(EffectiveFile(*I)); })
				.ColorAndOpacity_Lambda([I]() { return I->Name.IsEmpty() ? FSlateColor::UseSubduedForeground() : FSlateColor::UseForeground(); });
		}
		if (Column == ChunkNameColumns::Zip)
		{
			return SNew(STextBlock)
				.Text_Lambda([I]() { return FText::FromString(EffectiveZip(*I) + TEXT(".zip")); });
		}
		return SNew(STextBlock)
			.Text(FText::AsNumber(I->Assets.Num()))
			.ToolTipText(FText::FromString(FString::Join(I->Labels, TEXT("\n"))));
	}

private:
	TSharedPtr<FChunkNameItem> Item;
};

void SChunkNamesPanel::Construct(const FArguments& InArgs)
{
	OutputFolder = AEWPackaging::Settings()->PackagedModsFolder.Path;

	auto HasSelection = [this]() { return Selected.IsValid(); };

	TSharedRef<SWidget> Toolbar = AEWToolUI::MakeToolbar(
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
		[
			AEWToolUI::MakePrimaryButton(LOCTEXT("Package", "Package Project"),
				LOCTEXT("PackageTip", "Package for Windows (64-bit)."),
				[this]() { Save(); AEWPackaging::PackageProject(); },
				TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([]() { return !AEWStandalone::IsRunning(); })))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 8, 0)
		[
			AEWToolUI::MakeDangerButton(LOCTEXT("StopStandalone", "Stop Packaging"),
				LOCTEXT("StopStandaloneTip", "Stop after the current step and restore the tables."),
				[]() { AEWStandalone::Stop(); },
				TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([]() { return AEWStandalone::IsRunning(); })))
		]

		+ SHorizontalBox::Slot().FillWidth(1.f)
		[
			SNullWidget::NullWidget
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(16, 0, 0, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("Settings", "Settings..."), LOCTEXT("SettingsTip", "Open the plugin settings."),
				[]() { AEWToolUI::OpenSettings(TEXT("AEWModdingSettings")); })
		],
		TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SChunkNamesPanel::GetStatusText)));

	TSharedRef<SWidget> List = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
		[
			SNew(SSearchBox)
			.HintText(LOCTEXT("Search", "Filter chunks, names and assets"))
			.OnTextChanged_Lambda([this](const FText& Text) { FilterText = Text.ToString(); ApplyFilter(); })
		]
		+ SVerticalBox::Slot().FillHeight(1.f)
		[
			SAssignNew(ListView, SListView<TSharedPtr<FChunkNameItem>>)
			.ListItemsSource(&VisibleItems)
			.SelectionMode(ESelectionMode::Single)
			.OnGenerateRow(this, &SChunkNamesPanel::OnGenerateRow)
			.OnSelectionChanged_Lambda([this](TSharedPtr<FChunkNameItem> Item, ESelectInfo::Type) { Select(Item); })
			.HeaderRow
			(
				SNew(SHeaderRow)
				+ SHeaderRow::Column(ChunkNameColumns::Cook).DefaultLabel(LOCTEXT("ColCook", "Cook")).FixedWidth(44.f)
				+ SHeaderRow::Column(ChunkNameColumns::Chunk).DefaultLabel(LOCTEXT("ColChunk", "Chunk")).FillWidth(0.2f)
				+ SHeaderRow::Column(ChunkNameColumns::Name).DefaultLabel(LOCTEXT("ColName", "File name")).FillWidth(0.35f)
				+ SHeaderRow::Column(ChunkNameColumns::Zip).DefaultLabel(LOCTEXT("ColZip", "Zip")).FillWidth(0.33f)
				+ SHeaderRow::Column(ChunkNameColumns::Assets).DefaultLabel(LOCTEXT("ColAssets", "Assets")).FillWidth(0.12f)
			)
		];

	auto Field = [this](FString FChunkNameItem::* Member)
	{
		return SNew(SEditableTextBox)
			.IsEnabled_Lambda([this]() { return Selected.IsValid(); })
			.Text_Lambda([this, Member]() { return Selected.IsValid() ? FText::FromString((*Selected).*Member) : FText::GetEmpty(); })
			.OnTextChanged_Lambda([this, Member](const FText& T) { if (Selected.IsValid()) { (*Selected).*Member = T.ToString(); } })
			.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type) { Save(); });
	};

	TSharedRef<SWidget> Side = AEWToolUI::MakeSidePanel(
		SNew(SVerticalBox)

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakeSection(LOCTEXT("ChunkSection", "Chunk"),
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					AEWToolUI::MakeRow(LOCTEXT("Chunk", "Chunk"),
						SNew(STextBlock).Text_Lambda([this]()
						{
							return Selected.IsValid() ? FText::FromString(FString::Printf(TEXT("pakchunk%d"), Selected->Chunk)) : LOCTEXT("PickChunk", "(pick one on the left)");
						}))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					AEWToolUI::MakeRow(LOCTEXT("FileName", "File name"), Field(&FChunkNameItem::Name),
						LOCTEXT("FileNameTip", "Name the mod is shipped under. _P is added."))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					AEWToolUI::MakeRow(LOCTEXT("ZipName", "Zip"), Field(&FChunkNameItem::Zip),
						LOCTEXT("ZipTip", "Chunks with the same zip name share one archive."))
				]
)
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakeSection(LOCTEXT("LabelsSection", "Labels in this chunk"),
				SNew(SBox).MaxDesiredHeight(200.f)
				[
					SAssignNew(LabelView, SListView<TSharedPtr<TWeakObjectPtr<UPrimaryAssetLabel>>>)
					.ListItemsSource(&SelectedLabels)
					.SelectionMode(ESelectionMode::None)
					.OnGenerateRow(this, &SChunkNamesPanel::OnGenerateLabelRow)
				])
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakeSection(LOCTEXT("AssetsSection", "Assets in this chunk"),
				SNew(SBox).MinDesiredHeight(120.f).MaxDesiredHeight(320.f)
				[
					SAssignNew(AssetView, SListView<TSharedPtr<FString>>)
					.ListItemsSource(&SelectedAssets)
					.SelectionMode(ESelectionMode::None)
					.OnGenerateRow(this, &SChunkNamesPanel::OnGenerateAssetRow)
				])
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakeSection(LOCTEXT("OutputSection", "Output"),
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					AEWToolUI::MakeRow(LOCTEXT("Folder", "Output folder"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
						[
							SNew(SEditableTextBox)
							.Text_Lambda([this]() { return FText::FromString(OutputFolder); })
							.OnTextChanged_Lambda([this](const FText& T) { OutputFolder = T.ToString(); })
							.OnTextCommitted_Lambda([this](const FText&, ETextCommit::Type) { Save(); })
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							AEWToolUI::MakeButton(LOCTEXT("Browse", "..."), LOCTEXT("BrowseTip", "Choose a folder."), [this]() { BrowseFolder(); })
						])
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					AEWToolUI::MakeRow(LOCTEXT("Essentials", "Essentials"),
						AEWToolUI::MakeButton(LOCTEXT("EssentialsButton", "Package Default Essentials..."),
							LOCTEXT("EssentialsButtonTip", "Package Essentials_P: every table, plus the Essential Mods."),
							[this]() { Save(); AEWStandalone::PackageEssentials(); },
							TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([]() { return !AEWStandalone::IsRunning(); }))))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					AEWToolUI::MakeRow(LOCTEXT("Mode", "Packaging"),
						SNew(SCheckBox)
						.IsChecked_Lambda([]() { return AEWPackaging::Settings()->bPackageStandalone ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State)
						{
							GetMutableDefault<UAEWModdingSettings>()->bPackageStandalone = State == ECheckBoxState::Checked;
							Save();
						})
						.ToolTipText(LOCTEXT("StandaloneModeTip", "Package each mod with only its own table changes. Off = one combined build."))
						[
							SNew(STextBlock).Text(LOCTEXT("StandaloneModeText", "Package each mod on its own"))
						])
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					AEWToolUI::MakeRow(LOCTEXT("Auto", "After packaging"),
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(SCheckBox)
							.IsChecked_Lambda([]() { return AEWPackaging::Settings()->bRenamePackagedChunks ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
							.OnCheckStateChanged_Lambda([this](ECheckBoxState State)
							{
								GetMutableDefault<UAEWModdingSettings>()->bRenamePackagedChunks = State == ECheckBoxState::Checked;
								Save();
							})
							.ToolTipText(LOCTEXT("RenameTip", "Rename chunks to their file names."))
							[
								SNew(STextBlock).Text(LOCTEXT("RenameText", "Rename automatically"))
							]
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
						[
							SNew(SCheckBox)
							.IsChecked_Lambda([]() { return AEWPackaging::Settings()->bArchivePackagedChunks ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
							.OnCheckStateChanged_Lambda([this](ECheckBoxState State)
							{
								GetMutableDefault<UAEWModdingSettings>()->bArchivePackagedChunks = State == ECheckBoxState::Checked;
								Save();
							})
							.ToolTipText(LOCTEXT("ArchiveTip", "Put chunks into their archives."))
							[
								SNew(STextBlock).Text(LOCTEXT("ArchiveText", "Archive automatically"))
							]
						],
						LOCTEXT("AutoTip", "Packaged chunks are moved into the output folder."))
				])
		]

		+ SVerticalBox::Slot().AutoHeight()
		[
			AEWToolUI::MakeSection(LOCTEXT("SettingsArea", "Settings"), AEWToolUI::MakeSettingsView(GetMutableDefault<UAEWModdingSettings>()), true)
		]);

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ Toolbar ]
		+ SVerticalBox::Slot().FillHeight(1.f)[ AEWToolUI::MakeBody(List, Side, &LogText, 0.5f) ]
	];

	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	AddedHandle = AR.OnAssetAdded().AddSP(this, &SChunkNamesPanel::OnAssetChanged);
	RemovedHandle = AR.OnAssetRemoved().AddSP(this, &SChunkNamesPanel::OnAssetChanged);
	RenamedHandle = AR.OnAssetRenamed().AddSP(this, &SChunkNamesPanel::OnAssetRenamed);
	AEWPackaging::OnChunksChanged().AddSP(this, &SChunkNamesPanel::OnChunksChanged);
	FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(this, &SChunkNamesPanel::OnObjectChanged);

	Refresh();
}

SChunkNamesPanel::~SChunkNamesPanel()
{
	if (FModuleManager::Get().IsModuleLoaded("AssetRegistry"))
	{
		IAssetRegistry& AR = FModuleManager::GetModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		AR.OnAssetAdded().Remove(AddedHandle);
		AR.OnAssetRemoved().Remove(RemovedHandle);
		AR.OnAssetRenamed().Remove(RenamedHandle);
	}
}

void SChunkNamesPanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	if (bRefreshPending && FPlatformTime::Seconds() >= RefreshAt)
	{
		bRefreshPending = false;
		Refresh();
	}
}

void SChunkNamesPanel::QueueRefresh()
{
	bRefreshPending = true;
	RefreshAt = FPlatformTime::Seconds() + 1.0;
}

void SChunkNamesPanel::OnChunksChanged()
{
	bRefreshPending = true;
	RefreshAt = 0.0;
}

// A label edited by hand, in its own window.
void SChunkNamesPanel::OnObjectChanged(UObject* Object, FPropertyChangedEvent&)
{
	if (Object && Object->IsA<UPrimaryAssetLabel>())
	{
		OnChunksChanged();
	}
}

void SChunkNamesPanel::OnAssetChanged(const FAssetData& Asset)
{
	QueueRefresh();
}

void SChunkNamesPanel::OnAssetRenamed(const FAssetData& Asset, const FString& OldPath)
{
	QueueRefresh();
}

void SChunkNamesPanel::Refresh()
{
	const int32 SelectedChunk = Selected.IsValid() ? Selected->Chunk : INDEX_NONE;
	const TArray<TWeakObjectPtr<UPrimaryAssetLabel>> SelectedBefore = Selected.IsValid() ? Selected->LabelObjects : TArray<TWeakObjectPtr<UPrimaryAssetLabel>>();
	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	TArray<FAssetData> Labels;
	AR.GetAssetsByClass(UPrimaryAssetLabel::StaticClass()->GetFName(), Labels, true);

	TMap<int32, TSharedPtr<FChunkNameItem>> ByChunk;
	TMap<int32, TSet<FString>> Assets;
	for (const FAssetData& A : Labels)
	{
		if (!A.PackageName.ToString().StartsWith(TEXT("/Game/")))
		{
			continue;
		}
		UPrimaryAssetLabel* Label = Cast<UPrimaryAssetLabel>(A.GetAsset());
		if (!Label || Label->Rules.ChunkId <= 0)
		{
			continue;
		}
		const int32 Chunk = Label->Rules.ChunkId;
		TSharedPtr<FChunkNameItem>& Item = ByChunk.FindOrAdd(Chunk);
		if (!Item.IsValid())
		{
			Item = MakeShared<FChunkNameItem>();
			Item->Chunk = Chunk;
		}
		Item->Labels.Add(A.AssetName.ToString());
		Item->LabelObjects.Add(Label);
		TSet<FString>& Set = Assets.FindOrAdd(Chunk);
		if (Label->bLabelAssetsInMyDirectory)
		{
			TArray<FAssetData> InDir;
			AR.GetAssetsByPath(FName(*FPackageName::GetLongPackagePath(A.PackageName.ToString())), InDir, true);
			for (const FAssetData& D : InDir)
			{
				if (D.AssetClass != UPrimaryAssetLabel::StaticClass()->GetFName())
				{
					Set.Add(D.PackageName.ToString());
				}
			}
		}
		for (const TSoftObjectPtr<UObject>& Soft : Label->ExplicitAssets)
		{
			if (!Soft.IsNull())
			{
				Set.Add(Soft.ToSoftObjectPath().GetLongPackageName());
			}
		}
	}

	const UAEWModdingSettings* S = AEWPackaging::Settings();
	for (const FAEWChunkOutput& Out : S->ChunkOutputs)
	{
		if (TSharedPtr<FChunkNameItem>* Item = ByChunk.Find(Out.ChunkId))
		{
			(*Item)->Name = Out.Name;
			(*Item)->Zip = Out.Zip;
		}
	}

	AllItems.Reset();
	for (TPair<int32, TSharedPtr<FChunkNameItem>>& Pair : ByChunk)
	{
		Pair.Value->Assets = Assets.FindRef(Pair.Key).Array();
		Pair.Value->Assets.Sort();
		Pair.Value->Labels.Sort();
		AllItems.Add(Pair.Value);
	}
	AllItems.Sort([](const TSharedPtr<FChunkNameItem>& A, const TSharedPtr<FChunkNameItem>& B) { return A->Chunk < B->Chunk; });
	ApplyFilter();

	TSharedPtr<FChunkNameItem> Keep;
	for (const TSharedPtr<FChunkNameItem>& Item : VisibleItems)
	{
		if (Item->Chunk == SelectedChunk)
		{
			Keep = Item;
		}
	}
	for (int32 Index = 0; !Keep.IsValid() && Index < VisibleItems.Num(); ++Index)
	{
		// The chunk is gone because its last label moved: go along with it.
		if (SelectedBefore.Num() > 0 && VisibleItems[Index]->LabelObjects.Contains(SelectedBefore[0]))
		{
			Keep = VisibleItems[Index];
		}
	}
	if (Keep.IsValid() && ListView.IsValid())
	{
		ListView->SetSelection(Keep);
	}
	else
	{
		Select(nullptr);
	}
}

void SChunkNamesPanel::ApplyFilter()
{
	VisibleItems.Reset();
	for (const TSharedPtr<FChunkNameItem>& Item : AllItems)
	{
		bool bShow = FilterText.IsEmpty()
			|| FString::Printf(TEXT("pakchunk%d"), Item->Chunk).Contains(FilterText)
			|| Item->Name.Contains(FilterText)
			|| Item->Zip.Contains(FilterText);
		for (int32 i = 0; !bShow && i < Item->Assets.Num(); ++i)
		{
			bShow = Item->Assets[i].Contains(FilterText);
		}
		if (bShow)
		{
			VisibleItems.Add(Item);
		}
	}
	if (ListView.IsValid())
	{
		ListView->RequestListRefresh();
	}
}

void SChunkNamesPanel::Select(TSharedPtr<FChunkNameItem> Item)
{
	Selected = Item;
	SelectedAssets.Reset();
	SelectedLabels.Reset();
	if (Item.IsValid())
	{
		for (const TWeakObjectPtr<UPrimaryAssetLabel>& L : Item->LabelObjects)
		{
			SelectedLabels.Add(MakeShared<TWeakObjectPtr<UPrimaryAssetLabel>>(L));
		}
		for (const FString& Asset : Item->Assets)
		{
			SelectedAssets.Add(MakeShared<FString>(Asset));
		}
	}
	if (AssetView.IsValid())
	{
		AssetView->RequestListRefresh();
	}
	if (LabelView.IsValid())
	{
		LabelView->RequestListRefresh();
	}
}

void SChunkNamesPanel::Save()
{
	UAEWModdingSettings* S = GetMutableDefault<UAEWModdingSettings>();
	TSet<int32> Shown;
	TArray<FAEWChunkOutput> Outputs;
	for (const TSharedPtr<FChunkNameItem>& Item : AllItems)
	{
		Shown.Add(Item->Chunk);
		const FString Name = AEWPackaging::CleanModName(Item->Name);
		const FString Zip = AEWPackaging::CleanModName(Item->Zip);
		if (Name.IsEmpty() && Zip.IsEmpty())
		{
			continue;
		}
		FAEWChunkOutput Out;
		Out.ChunkId = Item->Chunk;
		Out.Name = Name;
		Out.Zip = AEWPackaging::CleanModName(Item->Zip);
		Outputs.Add(Out);
	}
	for (const FAEWChunkOutput& Old : S->ChunkOutputs)
	{
		if (!Shown.Contains(Old.ChunkId))
		{
			Outputs.Add(Old);
		}
	}
	Outputs.Sort([](const FAEWChunkOutput& A, const FAEWChunkOutput& B) { return A.ChunkId < B.ChunkId; });

	const FString Folder = OutputFolder.TrimStartAndEnd();
	S->ChunkOutputs = Outputs;
	S->PackagedModsFolder.Path = Folder;
	S->SaveConfig();
	S->UpdateDefaultConfigFile();
}

void SChunkNamesPanel::BrowseFolder()
{
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	if (!Desktop)
	{
		return;
	}
	const void* Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(AsShared());
	FString Start = OutputFolder.TrimStartAndEnd();
	if (Start.IsEmpty() || !FPaths::DirectoryExists(Start))
	{
		Start = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	}
	FString Picked;
	if (Desktop->OpenDirectoryDialog(Parent, LOCTEXT("BrowseTitle", "Output folder for packaged mods").ToString(), Start, Picked))
	{
		OutputFolder = FPaths::ConvertRelativePathToFull(Picked);
		Save();
	}
}

void SChunkNamesPanel::AddLog(const FString& Line)
{
	LogText += Line + TEXT("\n");
}

FText SChunkNamesPanel::GetStatusText() const
{
	if (AEWStandalone::IsRunning())
	{
		return AEWStandalone::Status();
	}
	int32 Named = 0;
	for (const TSharedPtr<FChunkNameItem>& Item : AllItems)
	{
		Named += Item->Name.TrimStartAndEnd().IsEmpty() ? 0 : 1;
	}
	const FString Folder = OutputFolder.TrimStartAndEnd().IsEmpty() ? FString(TEXT("Mods inside the packaging folder")) : OutputFolder.TrimStartAndEnd();
	const bool bRename = AEWPackaging::Settings()->bRenamePackagedChunks;
	const bool bArchive = AEWPackaging::Settings()->bArchivePackagedChunks;
	const TCHAR* After = bRename ? (bArchive ? TEXT("rename and archive") : TEXT("rename")) : (bArchive ? TEXT("archive") : TEXT("off"));
	int32 Cooked = 0;
	for (const TSharedPtr<FChunkNameItem>& Item : AllItems)
	{
		Cooked += ChunkCookState(*Item) != ECheckBoxState::Unchecked ? 1 : 0;
	}
	return FText::FromString(FString::Printf(TEXT("%d chunks, %d cooked, %d named    Output: %s    %s    After packaging: %s"),
		AllItems.Num(), Cooked, Named, *Folder, AEWPackaging::Settings()->bPackageStandalone ? TEXT("Each mod on its own") : TEXT("Combined build"),
		AEWPackaging::Settings()->bPackageStandalone ? (bArchive ? TEXT("rename and archive") : TEXT("rename")) : After));
}

TSharedRef<ITableRow> SChunkNamesPanel::OnGenerateRow(TSharedPtr<FChunkNameItem> Item, const TSharedRef<STableViewBase>& Owner)
{
	return SNew(SChunkNameRow, Owner, Item);
}

TSharedRef<ITableRow> SChunkNamesPanel::OnGenerateLabelRow(TSharedPtr<TWeakObjectPtr<UPrimaryAssetLabel>> Item, const TSharedRef<STableViewBase>& Owner)
{
	const TWeakObjectPtr<UPrimaryAssetLabel> Label = *Item;
	const FString Package = Label.IsValid() ? Label->GetOutermost()->GetName() : FString();
	const bool bCanMove = Label.IsValid() && !AEWPackaging::IsEssentialLabel(Package)
		&& FPackageName::ObjectPathToPackageName(AEWPackaging::Settings()->DataTablesLabel) != Package;
	return SNew(STableRow<TSharedPtr<TWeakObjectPtr<UPrimaryAssetLabel>>>, Owner)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
			SNew(SCheckBox)
			.ToolTipText(LOCTEXT("CookLabelTip", "Cook and package this label."))
			.IsChecked_Lambda([Label]() { return IsCooked(Label.Get()) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([Label](ECheckBoxState State)
			{
				if (Label.IsValid())
				{
					SetCooked({ Label.Get() }, State == ECheckBoxState::Checked);
				}
			})
			[
				SNew(STextBlock).Text(FText::FromString(Label.IsValid() ? Label->GetName() : FString()))
				.ToolTipText(FText::FromString(Label.IsValid() ? Label->GetPathName() : FString()))
			]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 1, 2, 1)
			[
				SNew(SBox).WidthOverride(60.f)
				[
					SNew(SNumericEntryBox<int32>)
					.AllowSpin(false)
					.IsEnabled(bCanMove)
					.ToolTipText(bCanMove ? LOCTEXT("MoveLabelTip", "Chunk of this label. Type the chunk of another mod to pack them together. 1 to 11 are reserved.")
						: LOCTEXT("FixedLabelTip", "Part of Essentials."))
					.Value_Lambda([Label]() { return Label.IsValid() ? TOptional<int32>(Label->Rules.ChunkId) : TOptional<int32>(); })
					.OnValueCommitted_Lambda([this, Label](int32 Value, ETextCommit::Type)
					{
						if (!Label.IsValid() || Label->Rules.ChunkId == Value)
						{
							return;
						}
						if (AEWPackaging::IsReservedChunk(Value))
						{
							AddLog(FString::Printf(TEXT("%d is reserved. Use %d or higher."), Value, AEWPackaging::FirstModChunk));
							return;
						}
						TArray<FString> Lines;
						AEWPackaging::SetLabelChunk(Label.Get(), Value, &Lines);
						for (const FString& Line : Lines) AddLog(Line);
					})
				]
			]
		];
}

TSharedRef<ITableRow> SChunkNamesPanel::OnGenerateAssetRow(TSharedPtr<FString> Item, const TSharedRef<STableViewBase>& Owner)
{
	return SNew(STableRow<TSharedPtr<FString>>, Owner)
		[
			SNew(STextBlock)
			.Text(FText::FromString(FPackageName::GetShortName(*Item)))
			.ToolTipText(FText::FromString(*Item))
		];
}

namespace AEWPackaging
{
	void OpenChunkNames()
	{
		FGlobalTabmanager::Get()->TryInvokeTab(SChunkNamesPanel::TabName);
	}
}

#undef LOCTEXT_NAMESPACE
