#include "SEntranceMaker.h"
#include "EntranceMakerSettings.h"
#include "AEWMadeList.h"
#include "AEWToolUI.h"

#include "AssetData.h"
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
	ThumbnailPool = MakeShareable(new FAssetThumbnailPool(8));

	FToolWindow Window;
	Window.Files = {
		AEWToolUI::MakeButton(LOCTEXT("New", "New"), LOCTEXT("NewTip", "Start another entrance."), [this]() { StartNew(); }),
		AEWToolUI::MakeAssetButton(LOCTEXT("Edit", "Edit..."), LOCTEXT("EditTip", "Pick an entrance you made."), { TEXT("LevelSequence") },
			[this](const FAssetData& Asset) { return !EntranceMaker::FindEntrance(Tables, Asset.PackageName).IsNone(); },
			[this](const FAssetData& Asset) { EditAsset(Asset); }) };
	Window.Actions = {
		AEWToolUI::MakeOrSaveButton(LOCTEXT("Make", "Make entrance"), [this]() { return Request.bEditing; },
			[this]() { return Tables.IsUsable() && (Request.bEditing || !Request.FbxFile.IsEmpty()); }, [this]() { DoMake(); }) };
	Window.Maintenance = {
		AEWToolUI::MakeButton(LOCTEXT("Reload", "Reload tables"), LOCTEXT("ReloadTip", "Read the tables again."), [this]() { ReloadTables(); }) };
	Window.Status = TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SEntranceMaker::GetStatusText));
	Window.List = SAssignNew(List, SMadeList)
		.Columns({ LOCTEXT("ColId", "ID"), LOCTEXT("ColName", "Name"), LOCTEXT("ColAsset", "Assets") })
		.OnPicked([this](const FString& Key) { EditRow(FName(*Key)); });
	Window.Main = {
		AEWToolUI::MakeSection(LOCTEXT("EntranceSection", "Entrance"), AEWToolUI::MakeFields({
			AEWToolUI::MakeRow(LOCTEXT("Fbx", "FBX file"),
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0, 0, 4, 0)
				[
					AEWToolUI::MakeTextField(&Request.FbxFile)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					AEWToolUI::MakeButton(LOCTEXT("Dots", "..."), LOCTEXT("DotsTip", "Pick the FBX exported by the Blender add-on."), [this]() { BrowseFbx(); })
				]),
			SNew(STextBlock)
				.AutoWrapText(true)
				.ColorAndOpacity(FSlateColor::UseSubduedForeground())
				.Text(this, &SEntranceMaker::GetSidecarText),
			AEWToolUI::MakeRow(LOCTEXT("Display", "Menu name"), AEWToolUI::MakeTextField(&Request.DisplayName),
				LOCTEXT("DisplayTip", "Name shown in the entrance menu.")),
			AEWToolUI::MakeRow(LOCTEXT("Short", "Asset name"),
				AEWToolUI::EnableIf([this]() { return !Request.bEditing; }, AEWToolUI::MakeTextField(&Request.ShortName)),
				LOCTEXT("ShortTip", "Letters and digits only.")),
			AEWToolUI::MakeRow(LOCTEXT("Template", "Template"),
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
				LOCTEXT("TemplateTip", "Sequence to copy. Stretched to the animation.")) })) };
	Window.Advanced = AEWToolUI::MakeFields({
			AEWToolUI::MakeRow(LOCTEXT("LocX", "Location X"), AEWToolUI::MakeFloat(&Request.Location.X), LOCTEXT("LocXTip", "Start X from the Blender add-on.")),
			AEWToolUI::MakeRow(LOCTEXT("LocY", "Location Y"), AEWToolUI::MakeFloat(&Request.Location.Y)),
			AEWToolUI::MakeRow(LOCTEXT("LocZ", "Location Z"), AEWToolUI::MakeFloat(&Request.Location.Z), LOCTEXT("LocZTip", "87 = feet on the stage.")),
			AEWToolUI::MakeRow(LOCTEXT("Yaw", "Yaw"), AEWToolUI::MakeFloat(&Request.Yaw), LOCTEXT("YawTip", "180 = facing the ring.")),
			AEWToolUI::MakeRow(LOCTEXT("EntranceId", "Entrance ID"),
				AEWToolUI::EnableIf([this]() { return !Request.bEditing; }, AEWToolUI::MakeIdField(&Request.EntranceID, [this]() { SuggestIds(true, false); })),
				LOCTEXT("EntranceIdTip", "Row in the entrance table.")),
			AEWToolUI::MakeRow(LOCTEXT("UnlockId", "Unlock ID"),
				AEWToolUI::EnableIf([this]() { return !Request.bEditing; }, AEWToolUI::MakeIdField(&Request.UnlockID, [this]() { SuggestIds(false, true); })),
				LOCTEXT("UnlockIdTip", "Each entrance needs its own.")) });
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
	AddLog(TEXT("Pick the FBX, name the entrance, then Make entrance. To change one, click it in the list."));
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
			Items.Add({ Row.ToString(), { Row.ToString(), Made.DisplayName, Made.ShortName } });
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
		AddLog(TEXT("warning: no .json next to the FBX; set Location X (Advanced) to the Start X shown in the Blender add-on."));
	}
	if (Request.ShortName.IsEmpty())
	{
		FString Short = Base;
		Short.RemoveFromStart(TEXT("Ent_"));
		Request.ShortName = EntranceMaker::CleanShortName(Short);
	}
}

void SEntranceMaker::StartNew()
{
	const UEntranceMakerSettings* Settings = GetDefault<UEntranceMakerSettings>();
	Request = FEntranceRequest();
	Request.Location = Settings->DefaultLocation;
	Request.Yaw = Settings->DefaultYaw;
	Request.TemplateSequence = Settings->TemplateSequence.ToString();
	Sidecar = FEntranceSidecar();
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
		AddLog(FString::Printf(TEXT("---- edit entrance %s \"%s\""), *Row.ToString(), *Request.DisplayName));
	}
}

void SEntranceMaker::DoMake()
{
	TArray<FString> Log;
	bool bOk = false;
	if (Request.bEditing && Request.FbxFile.IsEmpty())
	{
		AddLog(TEXT("---- save ") + Request.DisplayName);
		bOk = EntranceMaker::SaveFields(Tables, Request, Log);
	}
	else
	{
		AddLog(TEXT("---- make ") + Request.DisplayName);
		bOk = EntranceMaker::MakeEntrance(Tables, Request, Log);
		if (bOk)
		{
			Log.Add(TEXT("In game: pick the entrance in Create > Entrance (it is unlocked)."));
		}
	}
	for (const FString& Line : Log) AddLog(Line);
	if (bOk)
	{
		Request.bOverwrite = true;
		Request.bEditing = true;
		Request.ChunkID = 0;
		Request.FbxFile.Reset();
		RefreshList();
		List->Select(FString::FromInt(Request.EntranceID));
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
	return Request.bEditing ? FText::FromString(FString::Printf(TEXT("Editing entrance %d"), Request.EntranceID))
		: LOCTEXT("StatusNew", "New entrance");
}

FText SEntranceMaker::GetSidecarText() const
{
	if (Request.FbxFile.IsEmpty())
	{
		return Request.bEditing ? LOCTEXT("KeepAnimation", "Keeps its animation unless you pick a new FBX.") : LOCTEXT("NoFbx", "No FBX picked.");
	}
	if (!Sidecar.bValid)
	{
		return LOCTEXT("NoSidecar", "No .json from the Blender add-on next to this FBX: set Location X under Advanced.");
	}
	return FText::FromString(FString::Printf(TEXT("From the add-on: %s, %.1f s, Start X %.0f"), *Sidecar.Sections, Sidecar.Seconds, Sidecar.StartX));
}

#undef LOCTEXT_NAMESPACE
