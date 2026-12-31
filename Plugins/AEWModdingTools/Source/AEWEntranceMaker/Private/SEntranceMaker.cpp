#include "SEntranceMaker.h"
#include "SEntrancePreview.h"
#include "EntranceMakerSettings.h"
#include "AEWDelete.h"
#include "AEWMadeList.h"
#include "AEWToolUI.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetData.h"
#include "AssetThumbnail.h"
#include "DesktopPlatformModule.h"
#include "Editor.h"
#include "EditorStyleSet.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Framework/Application/SlateApplication.h"
#include "IDesktopPlatform.h"
#include "LevelSequence.h"
#include "Misc/Paths.h"
#include "PropertyCustomizationHelpers.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AEWEntranceMaker"

void SEntranceMaker::Construct(const FArguments& InArgs)
{
	ThumbnailPool = MakeShareable(new FAssetThumbnailPool(8));

	FToolWindow Window;
	Window.Files = {
		AEWToolUI::MakeButton(LOCTEXT("New", "New"), LOCTEXT("NewTip", "Start another one."), [this]() { StartNew(); }),
		AEWToolUI::MakeAssetButton(LOCTEXT("Edit", "Edit..."), LOCTEXT("EditTip", "Pick an entrance or celebration you made."), { TEXT("LevelSequence") },
			[this](const FAssetData& Asset) { return !EntranceMaker::FindEntrance(Tables, Asset.PackageName).IsNone(); },
			[this](const FAssetData& Asset) { EditAsset(Asset); }) };
	const auto CanMake = [this]() { return Tables.IsUsable() && (Request.bEditing || !Request.FbxFiles[0].IsEmpty()); };
	Window.Actions = {
		AEWToolUI::ShowIf([this]() { return !Request.bVictory; }, AEWToolUI::MakeOrSaveButton(LOCTEXT("Make", "Make entrance"), [this]() { return Request.bEditing; }, CanMake, [this]() { DoMake(); })),
		AEWToolUI::ShowIf([this]() { return Request.bVictory; }, AEWToolUI::MakeOrSaveButton(LOCTEXT("MakeVictory", "Make celebration"), [this]() { return Request.bEditing; }, CanMake, [this]() { DoMake(); })),
		AEWToolUI::ShowIf([this]() { return Request.bEditing; },
			AEWToolUI::MakeDangerButton(LOCTEXT("DeleteEntrance", "Delete..."), LOCTEXT("DeleteEntranceTip", "Delete it with its rows, unlock and assets."),
				[this]() { DeleteEntrance(); })) };
	Window.Maintenance = {
		AEWToolUI::MakeButton(LOCTEXT("Reload", "Reload tables"), LOCTEXT("ReloadTip", "Read the tables again."), [this]() { ReloadTables(); }) };
	Window.Status = TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SEntranceMaker::GetStatusText));
	SAssignNew(Preview, SEntrancePreview, &Request);
	Window.List = SNew(SSplitter)
		.Orientation(Orient_Vertical)
		+ SSplitter::Slot().Value(0.75f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.f).HAlign(HAlign_Fill)
			[
				SNew(SBox)
				.MinAspectRatio(16.f / 9.f)
				.MaxAspectRatio(16.f / 9.f)
				[
					Preview.ToSharedRef()
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
			[
				Preview->MakeTimeline()
			]
		]
		+ SSplitter::Slot().Value(0.25f)
		[
			SAssignNew(List, SMadeList)
			.Columns({ LOCTEXT("ColId", "ID"), LOCTEXT("ColName", "Name"), LOCTEXT("ColKind", "For"), LOCTEXT("ColAsset", "Assets") })
			.OnPicked([this](const FString& Key) { EditRow(FName(*Key)); })
		];
	Window.Main = {
		AEWToolUI::MakeSection(LOCTEXT("EntranceSection", "Entrance"), AEWToolUI::MakeFields({
			AEWToolUI::MakeRow(LOCTEXT("Purpose", "Make"),
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)
				[
					MakePurposeButton(false, LOCTEXT("PurposeEntrance", "Entrance"))
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					MakePurposeButton(true, LOCTEXT("PurposeVictory", "Victory celebration"))
				],
				LOCTEXT("PurposeTip", "A celebration plays in the ring after a win.")),
			AEWToolUI::MakeRow(LOCTEXT("Kind", "For"),
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)
				[
					MakeKindButton(EEntranceKind::Single, LOCTEXT("KindSingle", "One wrestler"))
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 12, 0)
				[
					MakeKindButton(EEntranceKind::Tag, LOCTEXT("KindTag", "Tag team"))
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					MakeKindButton(EEntranceKind::Trios, LOCTEXT("KindTrios", "Trios"))
				],
				LOCTEXT("KindTip", "Something saved for a tag team can become one for trios, nothing else changes.")),
			AEWToolUI::ShowIf([this]() { return Request.Kind == EEntranceKind::Single; }, AEWToolUI::MakeRow(LOCTEXT("Fbx", "FBX file"), MakeFbxField(0))),
			AEWToolUI::ShowIf([this]() { return Request.Kind != EEntranceKind::Single; }, AEWToolUI::MakeRow(LOCTEXT("Fbx1", "Member 1"), MakeFbxField(0), LOCTEXT("Fbx1Tip", "FBX of member 1. The others are filled in when their files end in _B and _C."))),
			MakeMember(1, LOCTEXT("Fbx2", "Member 2"), LOCTEXT("Offset2", "Offset 2")),
			MakeMember(2, LOCTEXT("Fbx3", "Member 3"), LOCTEXT("Offset3", "Offset 3")),
			SNew(STextBlock)
				.AutoWrapText(true)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Text(this, &SEntranceMaker::GetSidecarText),
			AEWToolUI::ShowIf([this]() { return !Request.bVictory; }, AEWToolUI::MakeRow(LOCTEXT("Display", "Menu name"), AEWToolUI::MakeTextField(&Request.DisplayName),
				LOCTEXT("DisplayTip", "Name shown in the entrance menu."))),
			AEWToolUI::ShowIf([this]() { return Request.bVictory; }, AEWToolUI::MakeFields({
				AEWToolUI::MakeRow(LOCTEXT("Winners", "Winners"), MakeTicks(&Request.bMen, LOCTEXT("Men", "Men"), &Request.bWomen, LOCTEXT("Women", "Women")),
					LOCTEXT("WinnersTip", "Both = mixed teams too.")),
				AEWToolUI::MakeRow(LOCTEXT("Matches", "Matches"), MakeTicks(&Request.bNormalMatches, LOCTEXT("NormalMatches", "Normal"), &Request.bTitleMatches, LOCTEXT("TitleMatches", "Title")),
					LOCTEXT("MatchesTip", "After which wins it can play.")) })),
			AEWToolUI::MakeRow(LOCTEXT("Short", "Asset name"),
				AEWToolUI::EnableIf([this]() { return !Request.bEditing; }, AEWToolUI::MakeTextField(&Request.ShortName)),
				LOCTEXT("ShortTip", "Letters and digits only.")) })),
		AEWToolUI::MakeSection(LOCTEXT("CameraSection", "Cameras and fades"), MakeCameras()) };
	Window.Advanced = AEWToolUI::MakeFields({
			AEWToolUI::ShowIf([this]() { return !Request.bVictory; }, AEWToolUI::MakeRow(LOCTEXT("Template", "Template"),
				SNew(SObjectPropertyEntryBox)
				.IsEnabled_Lambda([this]() { return !Request.bEditing; })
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
				LOCTEXT("TemplateTip", "Sequence to copy. Empty = make cameras and fades."))),
			AEWToolUI::MakeRow(LOCTEXT("LocX", "Location X"), AEWToolUI::MakeFloat(&Request.Location.X, 1.f), LOCTEXT("LocXTip", "Entrances: Start X from the Blender add-on. Ring = 0.")),
			AEWToolUI::MakeRow(LOCTEXT("LocY", "Location Y"), AEWToolUI::MakeFloat(&Request.Location.Y, 1.f)),
			AEWToolUI::MakeRow(LOCTEXT("LocZ", "Location Z"), AEWToolUI::MakeFloat(&Request.Location.Z, 0.2f), LOCTEXT("LocZTip", "Height of the feet. Stage = 87, ring = 0.")),
			AEWToolUI::MakeRow(LOCTEXT("Yaw", "Yaw"), AEWToolUI::MakeFloat(&Request.Yaw, 0.5f), LOCTEXT("YawTip", "On the stage, 180 = facing the ring.")),
			AEWToolUI::MakeRow(LOCTEXT("EntranceId", "ID"),
				AEWToolUI::EnableIf([this]() { return !Request.bEditing; }, AEWToolUI::MakeIdField(&Request.EntranceID, [this]() { SuggestIds(true, false); })),
				LOCTEXT("EntranceIdTip", "Row in the table and name of the folder.")),
			AEWToolUI::ShowIf([this]() { return !Request.bVictory; }, AEWToolUI::MakeRow(LOCTEXT("UnlockId", "Unlock ID"),
				AEWToolUI::EnableIf([this]() { return !Request.bEditing; }, AEWToolUI::MakeIdField(&Request.UnlockID, [this]() { SuggestIds(false, true); })),
				LOCTEXT("UnlockIdTip", "Each entrance needs its own."))) });
	Window.Packaging = AEWToolUI::MakePackagingSection(&Request.ChunkID, [this]()
	{
		return Request.ShortName.IsEmpty() || Request.EntranceID <= 0 ? FString()
			: EntranceMaker::FolderFor(Request) / (TEXT("PAL_") + EntranceMaker::AssetBase(Request));
	});
	Window.Settings = GetMutableDefault<UEntranceMakerSettings>();
	Window.Log = &LogText;
	ChildSlot[ AEWToolUI::MakeToolWindow(Window) ];

	GetMutableDefault<UEntranceMakerSettings>()->OnSettingChanged().AddSP(this, &SEntranceMaker::OnSettingsChanged);
	ReloadTables();
	StartNew();
	AddLog(TEXT("Pick the FBX, name it, then make it. To change one, click it in the list."));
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
	RefreshList();
}

void SEntranceMaker::RefreshList()
{
	TArray<FMadeItem> Items;
	for (const FName Row : EntranceMaker::MadeEntrances(Tables))
	{
		FEntranceRequest Made;
		if (EntranceMaker::ReadEntrance(Tables, Row, Made))
		{
			Items.Add({ Row.ToString(), { Row.ToString(), Made.DisplayName, EntranceMaker::KindName(Made.Kind) + (Made.bVictory ? TEXT(", victory") : TEXT("")), Made.ShortName } });
		}
	}
	List->SetItems(Items);
}

void SEntranceMaker::SuggestIds(bool bEntrance, bool bUnlock)
{
	if (!Tables.IsUsable())
	{
		return;
	}
	int32 EntranceID = 0;
	int32 UnlockID = 0;
	EntranceMaker::SuggestIds(Tables, Request.bVictory, EntranceID, UnlockID);
	if (bEntrance && EntranceID > 0) Request.EntranceID = EntranceID;
	if (bUnlock && UnlockID > 0) Request.UnlockID = UnlockID;
}

void SEntranceMaker::BrowseFbx(int32 Wrestler)
{
	IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
	if (!Desktop)
	{
		return;
	}
	TArray<FString> Files;
	const void* Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
	const FString& Known = Request.FbxFiles[Wrestler].IsEmpty() ? Request.FbxFiles[0] : Request.FbxFiles[Wrestler];
	const FString Start = Known.IsEmpty() ? FString() : FPaths::GetPath(Known);
	const uint32 Flags = Wrestler == 0 ? EFileDialogFlags::Multiple : EFileDialogFlags::None;
	if (Desktop->OpenFileDialog(Parent, TEXT("Pick the entrance FBX"), Start, FString(), TEXT("FBX animation (*.fbx)|*.fbx"), Flags, Files) && Files.Num() > 0)
	{
		SetFiles(Wrestler, Files);
	}
}

void SEntranceMaker::SetFiles(int32 Wrestler, TArray<FString> Files)
{
	const int32 Most = FEntranceRequest::MaxWrestlers;
	if (Files.Num() == 1)
	{
		SetFbx(Wrestler, Files[0]);
		const FString Base = FPaths::GetBaseFilename(Files[0], false);
		if (Wrestler != 0 || !Base.EndsWith(TEXT("_A")))
		{
			return;
		}
		int32 Found = 0;
		for (int32 i = 1; i < Most; ++i)
		{
			const FString Other = Base.LeftChop(1) + TCHAR('A' + i) + FPaths::GetExtension(Files[0], true);
			if (Found != i - 1 || !FPaths::FileExists(Other))
			{
				break;
			}
			if (CanBeKind(EEntranceKind(i)))
			{
				SetKind(EEntranceKind(i));
			}
			if (i < Request.Wrestlers())
			{
				SetFbx(i, Other);
			}
			Found = i;
		}
		return;
	}
	Files.Sort();
	if (Files.Num() > Most)
	{
		AddLog(FString::Printf(TEXT("warning: an entrance has %d wrestlers at most, the other files are left out."), Most));
		Files.SetNum(Most);
	}
	if (CanBeKind(EEntranceKind(Files.Num() - 1)))
	{
		SetKind(EEntranceKind(Files.Num() - 1));
	}
	for (int32 i = 0; i < FMath::Min(Files.Num(), Request.Wrestlers()); ++i)
	{
		SetFbx(i, Files[i]);
	}
}

void SEntranceMaker::SetFbx(int32 Wrestler, const FString& File)
{
	const FString Full = FPaths::ConvertRelativePathToFull(File);
	Request.FbxFiles[Wrestler] = Full;
	FEntranceSidecar& Sidecar = Sidecars[Wrestler];
	Sidecar = EntranceMaker::ReadSidecar(Full);
	FString Base = FPaths::GetBaseFilename(Full);
	if (Sidecar.bValid)
	{
		if (Wrestler == 0 && !Request.bVictory)
		{
			Request.Location = FVector(Sidecar.StartX, Sidecar.StartY, Sidecar.StartZ);
			Request.Yaw = Sidecar.Yaw;
		}
		if (!Sidecar.Name.IsEmpty())
		{
			Base = Sidecar.Name;
		}
		AddLog(FString::Printf(TEXT("%s: Start X %.0f, %.1f s, %s"), *FPaths::GetCleanFilename(Full), Sidecar.StartX, Sidecar.Seconds, *Sidecar.Sections));
	}
	else if (Wrestler == 0 && !Request.bVictory)
	{
		AddLog(TEXT("warning: no .json next to the FBX; set Location X (Advanced) to the Start X shown in the Blender add-on."));
	}
	for (int32 i = 1; i < Request.Wrestlers(); ++i)
	{
		if ((Wrestler == 0 || Wrestler == i) && Sidecars[0].bValid && Sidecars[i].bValid && !Request.FbxFiles[i].IsEmpty())
		{
			const FVector Apart(Sidecars[i].StartX - Sidecars[0].StartX, Sidecars[i].StartY - Sidecars[0].StartY, 0.f);
			Request.Offsets[i] = FRotator(0.f, Sidecars[0].Yaw, 0.f).UnrotateVector(Apart);
			if (!FMath::IsNearlyZero(FMath::FindDeltaAngleDegrees(Sidecars[i].Yaw, Sidecars[0].Yaw), 1.f))
			{
				AddLog(FString::Printf(TEXT("warning: member %d was exported with another yaw than member 1. All play with member 1's."), i + 1));
			}
		}
	}
	if (Request.ShortName.IsEmpty())
	{
		FString Short = Base;
		Short.RemoveFromStart(TEXT("Ent_"));
		Short.RemoveFromEnd(TEXT("_A"));
		Request.ShortName = EntranceMaker::CleanShortName(Short);
	}
}

bool SEntranceMaker::CanBeKind(EEntranceKind Kind) const
{
	return !Request.bEditing || Kind == Request.SavedKind || (Kind == EEntranceKind::Trios && Request.SavedKind == EEntranceKind::Tag);
}

void SEntranceMaker::SetKind(EEntranceKind Kind)
{
	Request.Kind = Kind;
}

void SEntranceMaker::SetVictory(bool bVictory)
{
	if (Request.bEditing || Request.bVictory == bVictory)
	{
		return;
	}
	const UEntranceMakerSettings* Settings = GetDefault<UEntranceMakerSettings>();
	const FEntranceSidecar& Sidecar = Sidecars[0];
	Request.bVictory = bVictory;
	Request.Location = bVictory ? FVector::ZeroVector : Sidecar.bValid ? FVector(Sidecar.StartX, Sidecar.StartY, Sidecar.StartZ) : Settings->DefaultLocation;
	Request.Yaw = bVictory ? 0.f : Sidecar.bValid ? Sidecar.Yaw : Settings->DefaultYaw;
	Request.TemplateSequence = bVictory ? FString() : Settings->TemplateSequence.ToString();
	SuggestIds();
}

TSharedRef<SWidget> SEntranceMaker::MakePurposeButton(bool bVictory, const FText& Text)
{
	return SNew(SCheckBox)
		.Style(FEditorStyle::Get(), "RadioButton")
		.IsEnabled_Lambda([this]() { return !Request.bEditing; })
		.IsChecked_Lambda([this, bVictory]() { return Request.bVictory == bVictory ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([this, bVictory](ECheckBoxState) { SetVictory(bVictory); })
		[
			SNew(STextBlock).Text(Text)
		];
}

TSharedRef<SWidget> SEntranceMaker::MakeTicks(bool* First, const FText& FirstText, bool* Second, const FText& SecondText)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeCheck(First)
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
		[
			SNew(STextBlock).Text(FirstText)
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeCheck(Second)
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			SNew(STextBlock).Text(SecondText)
		];
}

TSharedRef<SWidget> SEntranceMaker::MakeKindButton(EEntranceKind Kind, const FText& Text)
{
	return SNew(SCheckBox)
		.Style(FEditorStyle::Get(), "RadioButton")
		.IsEnabled_Lambda([this, Kind]() { return CanBeKind(Kind); })
		.IsChecked_Lambda([this, Kind]() { return Request.Kind == Kind ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([this, Kind](ECheckBoxState) { SetKind(Kind); })
		[
			SNew(STextBlock).Text(Text)
		];
}

TSharedRef<SWidget> SEntranceMaker::MakeFbxField(int32 Wrestler)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeTextField(&Request.FbxFiles[Wrestler])
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			AEWToolUI::MakeButton(LOCTEXT("Dots", "..."), LOCTEXT("DotsTip", "Pick the FBX exported by the Blender add-on."), [this, Wrestler]() { BrowseFbx(Wrestler); })
		];
}

TSharedRef<SWidget> SEntranceMaker::MakeMember(int32 Wrestler, const FText& Label, const FText& OffsetLabel)
{
	const auto Number = [this, Wrestler](int32 Axis)
	{
		return AEWToolUI::MakeLiveNumber([this, Wrestler, Axis]() { return &Request.Offsets[Wrestler][Axis]; }, 1.f, -MAX_flt, []() {});
	};
	return AEWToolUI::ShowIf([this, Wrestler]() { return Wrestler < Request.Wrestlers(); }, AEWToolUI::MakeFields({
		AEWToolUI::MakeRow(Label, MakeFbxField(Wrestler)),
		AEWToolUI::MakeRow(OffsetLabel,
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
			[
				Number(0)
			]
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[
				Number(1)
			],
			LOCTEXT("OffsetTip", "Ahead and right of the animation's own place, in cm. 0 = as in the FBX.")) }));
}

void SEntranceMaker::StartNew()
{
	const UEntranceMakerSettings* Settings = GetDefault<UEntranceMakerSettings>();
	Request = FEntranceRequest();
	Request.Location = Settings->DefaultLocation;
	Request.Yaw = Settings->DefaultYaw;
	Request.TemplateSequence = Settings->TemplateSequence.ToString();
	Request.Cameras.FadeIn = Settings->FadeOutSeconds;
	Request.Cameras.FadeOut = Settings->FadeOutSeconds;
	Preview->SetAnimations({});
	for (FEntranceSidecar& Sidecar : Sidecars)
	{
		Sidecar = FEntranceSidecar();
	}
	SuggestIds();
	List->Select(FString());
}

void SEntranceMaker::EditAsset(const FAssetData& Asset)
{
	const FName Row = EntranceMaker::FindEntrance(Tables, Asset.PackageName);
	if (Row.IsNone())
	{
		AddLog(FString::Printf(TEXT("%s isn't used by an entrance you made."), *Asset.AssetName.ToString()));
		return;
	}
	EditRow(Row);
}

void SEntranceMaker::EditRow(FName Row)
{
	StartNew();
	if (EntranceMaker::ReadEntrance(Tables, Row, Request))
	{
		List->Select(Row.ToString());
		AddLog(FString::Printf(TEXT("---- edit %s \"%s\""), *Row.ToString(), *Request.DisplayName));
		ShowAssets(Row, true);
	}
}

void SEntranceMaker::DoMake()
{
	TArray<FString> Log;
	bool bOk = false;
	if (Request.bVictory)
	{
		Request.DisplayName = Request.ShortName;
	}
	if (Request.bEditing && !Request.HasFiles() && Request.Kind == Request.SavedKind)
	{
		AddLog(TEXT("---- save ") + Request.DisplayName);
		bOk = EntranceMaker::SaveFields(Tables, Request, Log);
	}
	else
	{
		AddLog(TEXT("---- make ") + Request.DisplayName);
		Preview->SetAnimations({});
		bOk = EntranceMaker::MakeEntrance(Tables, Request, Log);
		if (bOk)
		{
			Log.Add(Request.bVictory ? (Request.Kind == EEntranceKind::Trios ? TEXT("In game: plays when a team of three wins, with a mod that supports trios celebrations.")
					: TEXT("In game: one of the celebrations the game picks from at random after a win."))
				: Request.Kind == EEntranceKind::Single ? TEXT("In game: pick the entrance in Create > Entrance (it is unlocked).")
				: Request.Kind == EEntranceKind::Tag ? TEXT("In game: pick the entrance in Create a Team > Entrance Scene (it is unlocked).")
				: TEXT("In game: pick it as Trios Entrance in Create a Team > Entrance Scene, for a team of three (it is unlocked)."));
		}
	}
	for (const FString& Line : Log) AddLog(Line);
	if (Request.bEditing || bOk)
	{
		const float Time = Preview->GetTime();
		ShowAssets(EntranceMaker::RowOf(Request), bOk && !Request.Cameras.bKnown);
		Preview->SetTime(Time);
	}
	if (bOk)
	{
		Request.bOverwrite = true;
		Request.bEditing = true;
		Request.ChunkID = 0;
		Request.SavedKind = Request.Kind;
		for (int32 i = 0; i < FEntranceRequest::MaxWrestlers; ++i)
		{
			Request.FbxFiles[i].Reset();
			Request.SavedOffsets[i] = Request.Offsets[i];
		}
		RefreshList();
		List->Select(EntranceMaker::RowOf(Request).ToString());
	}
}

void SEntranceMaker::DeleteEntrance()
{
	TArray<FString> Log;
	FAEWDeletePlan Plan;
	const bool bPlanned = EntranceMaker::PlanDelete(Tables, EntranceMaker::RowOf(Request), Plan, Log);
	if (bPlanned && !AEWDelete::Ask(Plan))
	{
		return;
	}
	if (bPlanned)
	{
		AddLog(TEXT("---- delete ") + Plan.What);
		Preview->SetAnimations({});
		Log.Add(AEWDelete::Run(Plan, Log) ? TEXT("Done.") : TEXT("Failed - see the errors above."));
	}
	for (const FString& Line : Log) AddLog(Line);
	RefreshList();
	if (EntranceMaker::MadeEntrances(Tables).Contains(EntranceMaker::RowOf(Request)))
	{
		List->Select(EntranceMaker::RowOf(Request).ToString());
	}
	else
	{
		StartNew();
	}
}

void SEntranceMaker::OnSettingsChanged(UObject*, FPropertyChangedEvent&)
{
	ReloadTables();
	ShowModel();
}

void SEntranceMaker::ShowModel()
{
	const UEntranceMakerSettings* Settings = GetDefault<UEntranceMakerSettings>();
	FString Problem;
	Preview->SetModel(SAEWPreview::FindModel(Settings->PreviewModel, Settings->Skeleton, Problem));
	if (!Problem.IsEmpty())
	{
		AddLog(Problem);
	}
}

void SEntranceMaker::ShowAssets(FName Row, bool bReadCameras)
{
	TArray<UAnimSequence*> Anims;
	ULevelSequence* Sequence = nullptr;
	EntranceMaker::LoadAssets(Tables, Row, Anims, Sequence);
	for (int32 i = 0; i < Anims.Num(); ++i)
	{
		Request.SavedOffsets[i] = EntranceMaker::ReadOffset(Anims[i]);
		if (bReadCameras)
		{
			Request.Offsets[i] = Request.SavedOffsets[i];
		}
	}
	if (bReadCameras)
	{
		FEntranceCameras Cameras;
		if (!EntranceCameras::Read(Sequence, Cameras))
		{
			Cameras.FadeIn = Request.Cameras.FadeIn;
			Cameras.FadeOut = Request.Cameras.FadeOut;
		}
		Request.Cameras = Cameras;
	}
	if (Anims.Num() > 0)
	{
		ShowModel();
	}
	Preview->SetAnimations(Anims);
}

FEntranceShot* SEntranceMaker::CurrentShot()
{
	TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	return Shots.Num() > 0 && Preview->IsReady() ? &Shots[EntranceCameras::ShotAt(Shots, Preview->GetTime())] : nullptr;
}

void SEntranceMaker::CutHere()
{
	TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	const float Time = Preview->GetTime();
	const int32 Index = EntranceCameras::ShotAt(Shots, Time);
	if (!Shots.IsValidIndex(Index))
	{
		return;
	}
	const float Start = EntranceCameras::StartOf(Shots, Index);
	const float End = EntranceCameras::EndOf(Shots, Index, Preview->GetSeconds());
	if (Time - Start < 0.3f || End - Time < 0.3f)
	{
		AddLog(TEXT("Move the time further away from the next cut first."));
		return;
	}
	const FEntranceCamera Now = EntranceCameras::Place(Shots, Index, Time, Preview->GetSeconds(), Preview->GetPath(), Request.Location, Request.Yaw);
	const bool bMoving = EntranceCameras::IsMoving(Shots, Index);
	Split(Index, Time);
	FEntranceShot& Before = Shots[Index];
	FEntranceShot& After = Shots[Index + 1];
	Before.bMoves = bMoving;
	After.bJoined = false;
	if (bMoving)
	{
		Before.To = EntranceCameras::MakeView(Now, Before.bFollow, Start, Time, Preview->GetPath(), Request.Location, Request.Yaw);
		After.From = EntranceCameras::MakeView(Now, After.bFollow, Time, Time, Preview->GetPath(), Request.Location, Request.Yaw);
	}
	Preview->SetTime(Time + 0.002f);
}

void SEntranceMaker::Split(int32 Index, float Time)
{
	TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	const float Start = EntranceCameras::StartOf(Shots, Index);
	const float End = EntranceCameras::EndOf(Shots, Index, Preview->GetSeconds());
	FEntranceShot Next = Shots[Index];
	if (!Next.bFollow)
	{
		const FVector Travelled = FRotator(0.f, Request.Yaw, 0.f).UnrotateVector(Preview->GetPath().At(Time, Request.Location, Request.Yaw) - Preview->GetPath().At(Start, Request.Location, Request.Yaw));
		Next.From.Position -= Travelled;
		Next.To.Position -= Travelled;
	}
	Next.Seconds = End - Time;
	Shots[Index].Seconds = Time - Start;
	Shots.Insert(Next, Index + 1);
}

void SEntranceMaker::GlideHere()
{
	TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	const float Time = Preview->GetTime();
	int32 Index = EntranceCameras::ShotAt(Shots, Time);
	if (!Shots.IsValidIndex(Index))
	{
		return;
	}
	const FEntranceCamera View = Preview->GetView();
	const float Start = EntranceCameras::StartOf(Shots, Index);
	const float End = EntranceCameras::EndOf(Shots, Index, Preview->GetSeconds());
	if (Time - Start >= 0.3f && End - Time < 0.3f)
	{
		if (Index == Shots.Num() - 1)
		{
			UseView(true);
		}
		else
		{
			AddLog(TEXT("Move the time a little further from the next shot first."));
		}
		return;
	}
	float Anchor = Start;
	if (Time - Start >= 0.3f)
	{
		Split(Index, Time);
		Shots[Index].bMoves = false;
		++Index;
		Anchor = Time;
	}
	Shots[Index].From = EntranceCameras::MakeView(View, Shots[Index].bFollow, Anchor, Time, Preview->GetPath(), Request.Location, Request.Yaw);
	Shots[Index].bJoined = Index > 0;
	Preview->SetTime(EntranceCameras::StartOf(Shots, Index) + 0.002f);
	Preview->SetThroughCameras(true);
}

bool SEntranceMaker::IsOneCamera() const
{
	const TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	return Shots.Num() > 1 && EntranceCameras::LastOf(Shots, 0) == Shots.Num() - 1;
}

void SEntranceMaker::JoinAll(bool bJoin)
{
	TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	for (int32 i = 1; i < Shots.Num(); ++i)
	{
		Shots[i].bJoined = bJoin;
	}
	Preview->SetThroughCameras(true);
}

void SEntranceMaker::RemoveShot()
{
	TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	const int32 Index = EntranceCameras::ShotAt(Shots, Preview->GetTime());
	if (Shots.Num() < 2 || !Shots.IsValidIndex(Index))
	{
		return;
	}
	Shots[Index > 0 ? Index - 1 : 1].Seconds += Shots[Index].Seconds;
	if (Shots.IsValidIndex(Index + 1))
	{
		Shots[Index + 1].bJoined &= Index > 0 && Shots[Index].bJoined;
	}
	Shots.RemoveAt(Index);
}

bool SEntranceMaker::CanHaveEnd() const
{
	const TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	const int32 Index = EntranceCameras::ShotAt(Shots, Preview->GetTime());
	return Shots.IsValidIndex(Index) && EntranceCameras::LastOf(Shots, Index) == Index;
}

void SEntranceMaker::ShowMoment(float Time)
{
	Preview->Pause();
	Preview->SetTime(Time);
	Preview->SetThroughCameras(true);
}

void SEntranceMaker::GoTo(bool bEnd)
{
	const TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	const int32 Index = EntranceCameras::ShotAt(Shots, Preview->GetTime());
	if (Shots.IsValidIndex(Index) && EntranceCameras::IsMoving(Shots, Index))
	{
		Preview->SetTime(bEnd ? EntranceCameras::EndOf(Shots, Index, Preview->GetSeconds()) - 0.01f : EntranceCameras::StartOf(Shots, Index) + 0.001f);
	}
	Preview->SetThroughCameras(true);
}

void SEntranceMaker::UseView(bool bEnd)
{
	if (FEntranceShot* Shot = CurrentShot())
	{
		const TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
		const float Start = EntranceCameras::StartOf(Shots, EntranceCameras::ShotAt(Shots, Preview->GetTime()));
		const float OldLens = bEnd && Shot->bMoves ? Shot->To.Lens : Shot->From.Lens;
		FEntranceView& View = bEnd ? Shot->To : Shot->From;
		View = EntranceCameras::MakeView(Preview->GetView(), Shot->bFollow, Start, Preview->GetTime(), Preview->GetPath(), Request.Location, Request.Yaw);
		View.Lens = OldLens;
		Shot->bMoves |= bEnd;
		GoTo(bEnd);
	}
}

void SEntranceMaker::NewCameras()
{
	Request.Cameras.Shots = EntranceCameras::DefaultShots(Preview->GetSeconds(), Request.Wrestlers());
	Request.Cameras.bKnown = true;
	Preview->SetThroughCameras(true);
	AddLog(TEXT("New cameras in the preview. Save changes puts them in the sequence."));
}

void SEntranceMaker::OpenSequence()
{
	TArray<UAnimSequence*> Anims;
	ULevelSequence* Sequence = nullptr;
	EntranceMaker::LoadAssets(Tables, EntranceMaker::RowOf(Request), Anims, Sequence);
	if (Sequence)
	{
		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Sequence);
	}
}

TSharedRef<SWidget> SEntranceMaker::MakeShotNumber(TFunction<float*(FEntranceShot&)> Field, float Step, float Lowest, int32 Side)
{
	return AEWToolUI::MakeLiveNumber([this, Field]()
	{
		FEntranceShot* Shot = CurrentShot();
		return Shot ? Field(*Shot) : nullptr;
	}, Step, Lowest, [this, Side]()
	{
		Preview->Pause();
		if (Side >= 0)
		{
			GoTo(Side == 1);
		}
	});
}

TSharedRef<SWidget> SEntranceMaker::MakeShotLength()
{
	return AEWToolUI::MakeLiveNumber([this]()
	{
		FEntranceShot* Shot = CurrentShot();
		LengthOf = Shot ? EntranceCameras::ShotAt(Request.Cameras.Shots, Preview->GetTime()) : INDEX_NONE;
		return Shot ? &Shot->Seconds : nullptr;
	}, 0.02f, 0.3f, [this]()
	{
		const TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
		Preview->Pause();
		if (Shots.IsValidIndex(LengthOf) && EntranceCameras::ShotAt(Shots, Preview->GetTime()) != LengthOf)
		{
			Preview->SetTime(EntranceCameras::EndOf(Shots, LengthOf, Preview->GetSeconds()) - 0.01f);
		}
	});
}

TSharedRef<SWidget> SEntranceMaker::MakeShotVector(FEntranceView FEntranceShot::* View, FVector FEntranceView::* Field, int32 Side)
{
	TSharedRef<SHorizontalBox> Box = SNew(SHorizontalBox);
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		Box->AddSlot().FillWidth(1.f).Padding(0, 0, Axis < 2 ? 4 : 0, 0)
		[
			MakeShotNumber([View, Field, Axis](FEntranceShot& Shot) { return &(Shot.*View.*Field)[Axis]; }, 1.f, -MAX_flt, Side)
		];
	}
	return Box;
}

TSharedRef<SWidget> SEntranceMaker::MakeShotCheck(bool FEntranceShot::* Field)
{
	return SNew(SCheckBox)
		.IsChecked_Lambda([this, Field]() { const FEntranceShot* Shot = CurrentShot(); return Shot && Shot->*Field ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([this, Field](ECheckBoxState State)
		{
			if (FEntranceShot* Shot = CurrentShot())
			{
				Shot->*Field = State == ECheckBoxState::Checked;
				if (Field == &FEntranceShot::bMoves && Shot->bMoves)
				{
					Shot->To = Shot->From;
				}
				if (Field == &FEntranceShot::bSoft)
				{
					TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
					const int32 Index = EntranceCameras::ShotAt(Shots, Preview->GetTime());
					for (int32 i = EntranceCameras::FirstOf(Shots, Index); i <= EntranceCameras::LastOf(Shots, Index); ++i)
					{
						Shots[i].bSoft = State == ECheckBoxState::Checked;
					}
				}
			}
		});
}

FText SEntranceMaker::GetShotText() const
{
	const TArray<FEntranceShot>& Shots = Request.Cameras.Shots;
	if (Shots.Num() == 0)
	{
		return LOCTEXT("OtherCameras", "This sequence's cameras weren't made with this window. Press New cameras to replace them, or edit them in Sequencer.");
	}
	const int32 Index = EntranceCameras::ShotAt(Shots, Preview->GetTime());
	return FText::FromString(FString::Printf(TEXT("Shot %d of %d, %.1f to %.1f s"), Index + 1, Shots.Num(),
		EntranceCameras::StartOf(Shots, Index), EntranceCameras::EndOf(Shots, Index, Preview->GetSeconds())));
}

TSharedRef<SWidget> SEntranceMaker::MakeCameras()
{
	const auto HasShots = [this]() { return CurrentShot() != nullptr; };
	const auto HasEnd = [this]() { const FEntranceShot* Shot = CurrentShot(); return Shot && Shot->bMoves && CanHaveEnd(); };
	const auto Moving = [this]() { return CurrentShot() && EntranceCameras::IsMoving(Request.Cameras.Shots, EntranceCameras::ShotAt(Request.Cameras.Shots, Preview->GetTime())); };
	const auto HasBefore = [this]() { return EntranceCameras::ShotAt(Request.Cameras.Shots, Preview->GetTime()) > 0; };
	const TAttribute<bool> Several = TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return Request.Cameras.Shots.Num() > 1; }));
	const TAttribute<bool> Free = TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return !Preview->IsThroughCameras(); }));
	TSharedRef<SWidget> Buttons = SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::ShowIf(HasShots, AEWToolUI::MakeButton(LOCTEXT("CutHere", "Cut here"), LOCTEXT("CutHereTip", "Start another shot at the current time."), [this]() { CutHere(); }))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::ShowIf(HasShots, AEWToolUI::MakeButton(LOCTEXT("RemoveShot", "Remove shot"), LOCTEXT("RemoveShotTip", "Remove this shot. The one before it gets longer."), [this]() { RemoveShot(); }, Several))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::ShowIf(HasShots, AEWToolUI::MakeButton(LOCTEXT("UseView", "Use this view"), LOCTEXT("UseViewTip", "Fly to a view in the preview, then give it to this shot."), [this]() { UseView(false); }, Free))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::ShowIf(HasShots, AEWToolUI::MakeButton(LOCTEXT("UseEnd", "Use as end"), LOCTEXT("UseEndTip", "The camera glides to the view you flew to."), [this]() { UseView(true); },
				TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return !Preview->IsThroughCameras() && CanHaveEnd(); }))))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("NewCameras", "New cameras"), LOCTEXT("NewCamerasTip", "Start over with the standard shots."), [this]() { NewCameras(); })
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			AEWToolUI::MakeButton(LOCTEXT("OpenSequence", "Sequencer"), LOCTEXT("OpenSequenceTip", "Open the saved sequence in Sequencer."), [this]() { OpenSequence(); })
		];
	TSharedRef<SWidget> Glides = AEWToolUI::ShowIf(HasShots, SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::MakeButton(LOCTEXT("GlideHere", "Glide to here"), LOCTEXT("GlideHereTip", "The camera reaches the view you flew to at the current time, without a cut."), [this]() { GlideHere(); }, Free)
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
		[
			AEWToolUI::ShowIf([this]() { return !IsOneCamera(); }, AEWToolUI::MakeButton(LOCTEXT("NoCuts", "No cuts"), LOCTEXT("NoCutsTip", "One camera glides through all shots."), [this]() { JoinAll(true); }, Several))
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			AEWToolUI::ShowIf([this]() { return IsOneCamera(); }, AEWToolUI::MakeButton(LOCTEXT("HardCuts", "Hard cuts"), LOCTEXT("HardCutsTip", "Cut between all shots again."), [this]() { JoinAll(false); }))
		]);
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			AEWToolUI::ShowIf([this]() { return !Preview->IsReady(); }, SNew(STextBlock)
				.AutoWrapText(true)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Text(LOCTEXT("CamerasLater", "Made with the entrance. Change them here afterwards.")))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			AEWToolUI::ShowIf([this]() { return Preview->IsReady(); }, SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
				[
					SNew(STextBlock).AutoWrapText(true).Text(this, &SEntranceMaker::GetShotText)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
				[
					Buttons
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
				[
					Glides
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					AEWToolUI::ShowIf(HasShots, AEWToolUI::MakeFields({
						AEWToolUI::MakeRow(LOCTEXT("ShotLength", "Length"), MakeShotLength(), LOCTEXT("ShotLengthTip", "Seconds. The last shot runs to the end.")),
						AEWToolUI::ShowIf(HasBefore, AEWToolUI::MakeRow(LOCTEXT("ShotJoined", "No cut before"), MakeShotCheck(&FEntranceShot::bJoined), LOCTEXT("ShotJoinedTip", "The camera glides here from the shot before."))),
						AEWToolUI::MakeRow(LOCTEXT("ShotFollow", "Moves along"), MakeShotCheck(&FEntranceShot::bFollow), LOCTEXT("ShotFollowTip", "Off = the camera doesn't travel with the wrestler.")),
						AEWToolUI::MakeRow(LOCTEXT("ShotPosition", "Position"), MakeShotVector(&FEntranceShot::From, &FEntranceView::Position, 0), LOCTEXT("ShotPositionTip", "Ahead, right and up from the wrestler's hips, in cm.")),
						AEWToolUI::MakeRow(LOCTEXT("ShotLook", "Look at"), MakeShotVector(&FEntranceShot::From, &FEntranceView::LookAt, 0), LOCTEXT("ShotLookTip", "Ahead, right and up from the wrestler's hips, in cm. 0 = the hips.")),
						AEWToolUI::MakeRow(LOCTEXT("ShotLens", "Lens"), MakeShotNumber([](FEntranceShot& Shot) { return &Shot.From.Lens; }, 0.2f, 8.f, 0), LOCTEXT("ShotLensTip", "Focal length in mm. Higher = closer.")),
						AEWToolUI::ShowIf([this]() { return CanHaveEnd(); }, AEWToolUI::MakeRow(LOCTEXT("ShotMoves", "End view"), MakeShotCheck(&FEntranceShot::bMoves), LOCTEXT("ShotMovesTip", "The camera glides from the view above to the one below."))),
						AEWToolUI::ShowIf(HasEnd, AEWToolUI::MakeRow(LOCTEXT("EndPosition", "End position"), MakeShotVector(&FEntranceShot::To, &FEntranceView::Position, 1), LOCTEXT("EndPositionTip", "Position at the end of the shot."))),
						AEWToolUI::ShowIf(HasEnd, AEWToolUI::MakeRow(LOCTEXT("EndLook", "End look at"), MakeShotVector(&FEntranceShot::To, &FEntranceView::LookAt, 1), LOCTEXT("EndLookTip", "Look at, at the end of the shot."))),
						AEWToolUI::ShowIf(HasEnd, AEWToolUI::MakeRow(LOCTEXT("EndLens", "End lens"), MakeShotNumber([](FEntranceShot& Shot) { return &Shot.To.Lens; }, 0.2f, 8.f, 1), LOCTEXT("EndLensTip", "Another value than Lens = zoom."))),
						AEWToolUI::ShowIf(Moving, AEWToolUI::MakeRow(LOCTEXT("ShotSoft", "Soft start/stop"), MakeShotCheck(&FEntranceShot::bSoft), LOCTEXT("ShotSoftTip", "Off = the same speed all the way."))),
						AEWToolUI::ShowIf([this]() { return !Request.bVictory; }, AEWToolUI::MakeRow(LOCTEXT("FadeIn", "Fade in"), AEWToolUI::MakeLiveNumber([this]() { return &Request.Cameras.FadeIn; }, 0.01f, 0.f, [this]() { ShowMoment(Request.Cameras.FadeIn * 0.5f); }), LOCTEXT("FadeInTip", "Seconds."))),
						AEWToolUI::ShowIf([this]() { return !Request.bVictory; }, AEWToolUI::MakeRow(LOCTEXT("FadeOut", "Fade out"), AEWToolUI::MakeLiveNumber([this]() { return &Request.Cameras.FadeOut; }, 0.01f, 0.f, [this]() { ShowMoment(Preview->GetSeconds() - Request.Cameras.FadeOut * 0.5f); }), LOCTEXT("FadeOutTip", "Seconds."))) }))
				])
		];
}

FText SEntranceMaker::GetStatusText() const
{
	if (!Tables.IsUsable())
	{
		return LOCTEXT("NoTables", "Tables not loaded - check Settings.");
	}
	return Request.bEditing ? FText::FromString(FString::Printf(TEXT("Editing %s %d"), Request.bVictory ? TEXT("celebration") : TEXT("entrance"), Request.EntranceID))
		: Request.bVictory ? LOCTEXT("StatusNewVictory", "New celebration") : LOCTEXT("StatusNew", "New entrance");
}

FText SEntranceMaker::GetSidecarText() const
{
	const FEntranceSidecar& Sidecar = Sidecars[0];
	if (Request.FbxFiles[0].IsEmpty())
	{
		return Request.bEditing ? LOCTEXT("KeepAnimation", "Keeps its animation unless you pick a new FBX.") : LOCTEXT("NoFbx", "No FBX picked.");
	}
	if (Request.bVictory)
	{
		return LOCTEXT("InRing", "Plays from the middle of the ring.");
	}
	if (!Sidecar.bValid)
	{
		return LOCTEXT("NoSidecar", "No .json from the Blender add-on next to this FBX: set Location X under Advanced.");
	}
	return FText::FromString(FString::Printf(TEXT("From the add-on: %s, %.1f s, Start X %.0f"), *Sidecar.Sections, Sidecar.Seconds, Sidecar.StartX));
}

#undef LOCTEXT_NAMESPACE
