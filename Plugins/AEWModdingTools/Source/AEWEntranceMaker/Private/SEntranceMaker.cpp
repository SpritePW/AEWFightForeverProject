#include "SEntranceMaker.h"
#include "EntranceMakerSettings.h"
#include "AEWToolUI.h"

#include "AssetThumbnail.h"
#include "DesktopPlatformModule.h"
#include "Engine/DataTable.h"
#include "Framework/Application/SlateApplication.h"
#include "IDesktopPlatform.h"
#include "LevelSequence.h"
#include "Misc/Paths.h"
#include "PropertyCustomizationHelpers.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AEWEntranceMaker"

void SEntranceMaker::Construct(const FArguments& InArgs)
{
	const UEntranceMakerSettings* Settings = GetDefault<UEntranceMakerSettings>();
	ThumbnailPool = MakeShareable(new FAssetThumbnailPool(8));
	Request.Location = Settings->DefaultLocation;
	Request.Yaw = Settings->DefaultYaw;
	Request.TemplateSequence = Settings->TemplateSequence.ToString();

	TSharedRef<SWidget> Toolbar = AEWToolUI::MakeToolbar(
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("Browse", "Pick FBX..."), LOCTEXT("BrowseTip", "Choose the FBX exported from Blender."),
				[this]() { BrowseFbx(); })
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
			AEWToolUI::MakePrimaryButton(LOCTEXT("Make", "Make entrance"),
				LOCTEXT("MakeTip", "Create the animation, montage, sequence and table rows."),
				[this]() { DoMake(); }, TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return Tables.IsUsable() && !Request.FbxFile.IsEmpty(); })))
		]
		+ SHorizontalBox::Slot().FillWidth(1.f)
		[
			SNullWidget::NullWidget
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(16, 0, 0, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("Settings", "Settings..."), LOCTEXT("SettingsTip", "Project Settings > Plugins > Entrance Maker"),
				[this]() { AEWToolUI::OpenSettings(GetDefault<UEntranceMakerSettings>()->GetSectionName()); })
		],
		TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SEntranceMaker::GetStatusText)));

	auto Row = [](const FText& Label, TSharedRef<SWidget> Content, const FText& Tip = FText::GetEmpty())
	{
		return AEWToolUI::MakeRow(Label, Content, Tip);
	};

	TSharedRef<SWidget> Side = AEWToolUI::MakeSidePanel(
		SNew(SVerticalBox)

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakeSection(LOCTEXT("AnimSection", "Animation"),
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					Row(LOCTEXT("Fbx", "FBX file"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
						[
							AEWToolUI::MakeTextField(&Request.FbxFile, LOCTEXT("FbxHint", "Exported by the Blender add-on"))
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							AEWToolUI::MakeButton(LOCTEXT("Dots", "..."), LOCTEXT("DotsTip", "Pick the FBX"), [this]() { BrowseFbx(); })
						])
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2, 0, 0)
				[
					SNew(STextBlock)
					.AutoWrapText(true)
					.ColorAndOpacity(FSlateColor::UseSubduedForeground())
					.Text(this, &SEntranceMaker::GetSidecarText)
				])
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakeSection(LOCTEXT("EntranceSection", "Entrance"),
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[ Row(LOCTEXT("Display", "Menu name"), AEWToolUI::MakeTextField(&Request.DisplayName, LOCTEXT("DisplayHint", "e.g. The Rock (2K)")),
					LOCTEXT("DisplayTip", "Name shown in the entrance menu.")) ]
				+ SVerticalBox::Slot().AutoHeight()[ Row(LOCTEXT("Short", "Asset name"), AEWToolUI::MakeTextField(&Request.ShortName, LOCTEXT("ShortHint", "e.g. TheRock2K")),
					LOCTEXT("ShortTip", "Letters and digits only. Used in the asset names.")) ]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Row(LOCTEXT("EntranceId", "Entrance ID"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)[ MakeNumber(&Request.EntranceID) ]
						+ SHorizontalBox::Slot().AutoWidth()[ AEWToolUI::MakeButton(LOCTEXT("NextE", "Next free"), LOCTEXT("NextETip", "Lowest unused entrance row number in the mod range"), [this]() { SuggestIds(true, false); }) ],
						LOCTEXT("EntranceIdTip", "Row name of the entrance table; also the folder 000_<ID>."))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Row(LOCTEXT("UnlockId", "Unlock ID"),
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)[ MakeNumber(&Request.UnlockID) ]
						+ SHorizontalBox::Slot().AutoWidth()[ AEWToolUI::MakeButton(LOCTEXT("NextU", "Next free"), LOCTEXT("NextUTip", "Lowest unused unlock ID in the mod range"), [this]() { SuggestIds(false, true); }) ],
						LOCTEXT("UnlockIdTip", "Each entrance needs its own unlock item."))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Row(LOCTEXT("Overwrite", "Update existing"),
						SNew(SCheckBox)
						.IsChecked_Lambda([this]() { return Request.bOverwrite ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
						.OnCheckStateChanged_Lambda([this](ECheckBoxState State) { Request.bOverwrite = State == ECheckBoxState::Checked; }),
						LOCTEXT("OverwriteTip", "Replace the entrance that has this ID."))
				])
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakeSection(LOCTEXT("PlaceSection", "Placement"),
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[ Row(LOCTEXT("LocX", "Location X"), MakeFloat(&Request.Location.X), LOCTEXT("LocXTip", "Start X from the Blender add-on")) ]
				+ SVerticalBox::Slot().AutoHeight()[ Row(LOCTEXT("LocY", "Location Y"), MakeFloat(&Request.Location.Y)) ]
				+ SVerticalBox::Slot().AutoHeight()[ Row(LOCTEXT("LocZ", "Location Z"), MakeFloat(&Request.Location.Z), LOCTEXT("LocZTip", "87 = feet on the stage")) ]
				+ SVerticalBox::Slot().AutoHeight()[ Row(LOCTEXT("Yaw", "Yaw"), MakeFloat(&Request.Yaw), LOCTEXT("YawTip", "180 = facing the ring")) ])
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakeSection(LOCTEXT("SeqSection", "Sequence"),
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					Row(LOCTEXT("Template", "Template"),
						SNew(SObjectPropertyEntryBox)
						.AllowedClass(ULevelSequence::StaticClass())
						.ObjectPath_Lambda([this]() { return Request.TemplateSequence; })
						.OnObjectChanged_Lambda([this](const FAssetData& Asset)
						{
							Request.TemplateSequence = Asset.IsValid() ? Asset.ObjectPath.ToString() : FString();
							UEntranceMakerSettings* Mutable = GetMutableDefault<UEntranceMakerSettings>();
							Mutable->TemplateSequence = FSoftObjectPath(Request.TemplateSequence);
							Mutable->UpdateDefaultConfigFile();
						})
						.ThumbnailPool(ThumbnailPool)
						.AllowClear(true),
						LOCTEXT("TemplateTip", "Copied and stretched to the animation length; the fade-out moves to the end."))
				])
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakeSection(LOCTEXT("PlanSection", "Will create"),
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text(this, &SEntranceMaker::GetPlanText))
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			AEWToolUI::MakePackagingSection(&Request.ChunkID, [this]()
			{
				return Request.ShortName.IsEmpty() || Request.EntranceID <= 0 ? FString()
					: EntranceMaker::FolderFor(Request) / (TEXT("PAL_") + EntranceMaker::AssetBase(Request));
			})
		]

		+ SVerticalBox::Slot().AutoHeight()
		[
			AEWToolUI::MakeSection(LOCTEXT("SettingsArea", "Settings"), AEWToolUI::MakeSettingsView(GetMutableDefault<UEntranceMakerSettings>()), true)
		]);

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ Toolbar ]
		+ SVerticalBox::Slot().FillHeight(1.f)[ AEWToolUI::MakeBody(nullptr, Side, &LogText) ]
	];

	GetMutableDefault<UEntranceMakerSettings>()->OnSettingChanged().AddSP(this, &SEntranceMaker::OnSettingsChanged);
	ReloadTables();
	SuggestIds();
	AddLog(TEXT("Pick the FBX from the Blender add-on, name the entrance, then Make entrance."));
}

TSharedRef<SWidget> SEntranceMaker::MakeNumber(int32* Target)
{
	return SNew(SNumericEntryBox<int32>)
		.AllowSpin(false)
		.Value_Lambda([Target]() { return TOptional<int32>(*Target); })
		.OnValueChanged_Lambda([Target](int32 V) { *Target = V; })
		.OnValueCommitted_Lambda([Target](int32 V, ETextCommit::Type) { *Target = V; });
}

TSharedRef<SWidget> SEntranceMaker::MakeFloat(float* Target)
{
	return SNew(SNumericEntryBox<float>)
		.AllowSpin(false)
		.Value_Lambda([Target]() { return TOptional<float>(*Target); })
		.OnValueChanged_Lambda([Target](float V) { *Target = V; })
		.OnValueCommitted_Lambda([Target](float V, ETextCommit::Type) { *Target = V; });
}

void SEntranceMaker::AddLog(const FString& Line)
{
	if (!LogText.IsEmpty())
	{
		LogText += TEXT("\n");
	}
	LogText += Line;
	UE_LOG(LogAEWEntranceMaker, Log, TEXT("%s"), *Line);
}

void SEntranceMaker::ReloadTables()
{
	TArray<FString> Errors;
	Tables = EntranceMaker::LoadTables(Errors);
	for (const FString& E : Errors)
	{
		AddLog(TEXT("ERROR: ") + E);
	}
	if (Tables.IsUsable())
	{
		AddLog(FString::Printf(TEXT("Tables loaded: %s (%d rows), %s (%d rows)."),
			*Tables.Entrance->GetName(), Tables.Entrance->GetRowMap().Num(), *Tables.Unlock->GetName(), Tables.Unlock->GetRowMap().Num()));
	}
}

void SEntranceMaker::SuggestIds(bool bEntrance, bool bUnlock)
{
	if (!Tables.IsUsable())
	{
		return;
	}
	int32 EntranceID = 0;
	int32 UnlockID = 0;
	EntranceMaker::SuggestIds(Tables, EntranceID, UnlockID);
	if (bEntrance && EntranceID > 0) Request.EntranceID = EntranceID;
	if (bUnlock && UnlockID > 0) Request.UnlockID = UnlockID;
}

void SEntranceMaker::BrowseFbx()
{
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	if (!Desktop)
	{
		return;
	}
	TArray<FString> Files;
	const void* Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
	const FString Start = Request.FbxFile.IsEmpty() ? FString() : FPaths::GetPath(Request.FbxFile);
	if (Desktop->OpenFileDialog(Parent, TEXT("Pick the entrance FBX"), Start, FString(), TEXT("FBX animation (*.fbx)|*.fbx"), EFileDialogFlags::None, Files) && Files.Num() > 0)
	{
		SetFbx(Files[0]);
	}
}

void SEntranceMaker::SetFbx(const FString& File)
{
	Request.FbxFile = FPaths::ConvertRelativePathToFull(File);
	Sidecar = EntranceMaker::ReadSidecar(Request.FbxFile);
	FString Base = FPaths::GetBaseFilename(Request.FbxFile);
	if (Sidecar.bValid)
	{
		Request.Location = FVector(Sidecar.StartX, Sidecar.StartY, Sidecar.StartZ);
		Request.Yaw = Sidecar.Yaw;
		if (!Sidecar.Name.IsEmpty())
		{
			Base = Sidecar.Name;
		}
		AddLog(FString::Printf(TEXT("%s: Start X %.0f, %.1f s, %s"), *FPaths::GetCleanFilename(Request.FbxFile), Sidecar.StartX, Sidecar.Seconds, *Sidecar.Sections));
	}
	else
	{
		AddLog(TEXT("warning: no .json next to the FBX; set Location X to the Start X shown in the Blender add-on."));
	}
	if (Request.ShortName.IsEmpty())
	{
		FString Short = Base;
		Short.RemoveFromStart(TEXT("Ent_"));
		Request.ShortName = EntranceMaker::CleanShortName(Short);
	}
}

void SEntranceMaker::CheckOnly()
{
	TArray<FString> Errors;
	TArray<FString> Warnings;
	EntranceMaker::Validate(Tables, Request, Errors, Warnings);
	AddLog(TEXT("---- check"));
	for (const FString& E : Errors) AddLog(TEXT("ERROR: ") + E);
	for (const FString& W : Warnings) AddLog(TEXT("warning: ") + W);
	if (Errors.Num() == 0)
	{
		AddLog(TEXT("OK - ready to make."));
	}
}

void SEntranceMaker::DoMake()
{
	AddLog(TEXT("---- make ") + Request.DisplayName);
	TArray<FString> Log;
	const bool bOk = EntranceMaker::MakeEntrance(Tables, Request, Log);
	for (const FString& Line : Log) AddLog(Line);
	if (bOk)
	{
		AddLog(TEXT("In game: pick the entrance in Create > Entrance (it is unlocked)."));
		Request.bOverwrite = true;
		Request.ChunkID = 0;
	}
}

void SEntranceMaker::OnSettingsChanged(UObject*, FPropertyChangedEvent&)
{
	ReloadTables();
}

FText SEntranceMaker::GetStatusText() const
{
	if (!Tables.IsUsable())
	{
		return LOCTEXT("NoTables", "Tables not loaded - check Settings.");
	}
	return FText::FromString(FString::Printf(TEXT("Entrances: %s (%d rows)    Unlocks: %s (%d rows)"),
		*Tables.Entrance->GetName(), Tables.Entrance->GetRowMap().Num(), *Tables.Unlock->GetName(), Tables.Unlock->GetRowMap().Num()));
}

FText SEntranceMaker::GetSidecarText() const
{
	if (Request.FbxFile.IsEmpty())
	{
		return LOCTEXT("NoFbx", "No FBX picked.");
	}
	if (!Sidecar.bValid)
	{
		return LOCTEXT("NoSidecar", "No .json from the Blender add-on next to this FBX: set Location X yourself.");
	}
	return FText::FromString(FString::Printf(TEXT("From the add-on: %s, %.1f s, Start X %.0f"), *Sidecar.Sections, Sidecar.Seconds, Sidecar.StartX));
}

FText SEntranceMaker::GetPlanText() const
{
	if (Request.ShortName.IsEmpty() || Request.EntranceID <= 0)
	{
		return LOCTEXT("NoPlan", "Set the asset name and IDs.");
	}
	const FString Folder = EntranceMaker::FolderFor(Request);
	const FString Base = EntranceMaker::AssetBase(Request);
	return FText::FromString(FString::Printf(
		TEXT("%s/\n  LS_%s\n  FBX/A_%s\n  FBX/AM_%s\n  PAL_%s\nEntrance row %d, unlock row Item%d"),
		*Folder, *Base, *Base, *Base, *Base, Request.EntranceID, Request.UnlockID));
}

#undef LOCTEXT_NAMESPACE
