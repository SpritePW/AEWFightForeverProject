#include "SArenaMakerPanel.h"
#include "AEWArenaMakerSettings.h"
#include "AEWMadeList.h"
#include "AEWToolUI.h"
#include "AEWPackaging.h"
#include "AEWModdingSettings.h"
#include "AssetRegistryModule.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "HAL/PlatformTime.h"

#include "Misc/OutputDevice.h"
#include "Styling/CoreStyle.h"
#include "Misc/PackageName.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AEWArenaMaker"

class FArenaLogCapture : public FOutputDevice
{
public:
	explicit FArenaLogCapture(TFunction<void(const FString&)> InSink) : Sink(MoveTemp(InSink)) {}

	virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
	{
		static const FName ArenaCategory(TEXT("LogAEWArena"));
		if (Category == ArenaCategory && IsInGameThread() && Sink)
		{
			FString Line(V);
			if (Verbosity == ELogVerbosity::Error)
			{
				Line = TEXT("ERROR: ") + Line;
			}
			else if (Verbosity == ELogVerbosity::Warning)
			{
				Line = TEXT("warning: ") + Line;
			}
			Sink(Line);
		}
	}

private:
	TFunction<void(const FString&)> Sink;
};

void SArenaMakerPanel::Construct(const FArguments& InArgs)
{
	const UAEWArenaMakerSettings* S = GetDefault<UAEWArenaMakerSettings>();
	ParentFolder = S->DefaultParentFolder.Path;

	LogCapture = MakeShared<FArenaLogCapture>([this](const FString& Line) { LogText += Line + TEXT("\n"); });
	GLog->AddOutputDevice(LogCapture.Get());

	auto CanCreate = [this]() { return Selected.IsValid() && !IdProblem() && !Name.TrimStartAndEnd().IsEmpty(); };

	TSharedRef<SWidget> Packaging = AEWToolUI::MakePackagingSection(&ChunkId, [this]()
	{
		if (IsEditing())
		{
			return FPackageName::GetLongPackagePath(EditedMap) / (TEXT("PAL_") + FPackageName::GetShortName(EditedMap));
		}
		const FString Folder = ParentFolder.TrimStartAndEnd();
		return Name.TrimStartAndEnd().IsEmpty() || Folder.IsEmpty() ? FString() : Folder / MapName() / (TEXT("PAL_") + MapName());
	});
	Packaging->SetEnabled(TAttribute<bool>::Create(TAttribute<bool>::FGetter::CreateLambda([this]() { return bCreateLabel || IsEditing(); })));

	FToolWindow Window;
	Window.Files = {
		AEWToolUI::MakeButton(LOCTEXT("New", "New"), LOCTEXT("NewTip", "Start another arena."), [this]() { StartNew(); }),
		AEWToolUI::MakeAssetButton(LOCTEXT("Edit", "Edit..."), LOCTEXT("EditTip", "Pick an arena you made."), { TEXT("World") },
			[](const FAssetData& Asset)
			{
				int32 Id = 0;
				FString Shown;
				return UAEWArenaTools::ReadArena(Asset.PackageName.ToString(), Id, Shown);
			},
			[this](const FAssetData& Asset) { EditAsset(Asset); }) };
	Window.Actions = {
		AEWToolUI::MakeOrSaveButton(LOCTEXT("Create", "Make arena"), [this]() { return IsEditing(); }, [this, CanCreate]() { return IsEditing() || CanCreate(); },
			[this]() { IsEditing() ? SaveArena() : Create(); }),
		AEWToolUI::ShowIf([this]() { return IsEditing(); },
			AEWToolUI::MakeButton(LOCTEXT("OpenMap", "Open map"), LOCTEXT("OpenMapTip", "Open this arena in the level editor."), [this]() { OpenMap(); })),
		AEWToolUI::MakeButton(LOCTEXT("RingLook", "Ring editor"), LOCTEXT("RingLookTip", "Edit the open arena's ring."), []() { UAEWArenaTools::OpenRingLook(); }) };
	Window.Maintenance = {
		AEWToolUI::MakeButton(LOCTEXT("Sync", "Clean up list..."), LOCTEXT("SyncTip", "Remove deleted arenas and renumber the rest."),
			[this]() { UAEWArenaTools::SyncArenaList(GetDefault<UAEWArenaMakerSettings>()->bRenumberOnDelete, true); Refresh(); }) };
	Window.Status = TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SArenaMakerPanel::GetStatusText));
	Window.List = SAssignNew(List, SMadeList)
		.Columns({ LOCTEXT("ColId", "ID"), LOCTEXT("ColName", "Name"), LOCTEXT("ColMap", "Map") })
		.OnPicked([this](const FString& Map) { EditMap(Map); });
	Window.Main = {
		AEWToolUI::MakeSection(LOCTEXT("ArenaSection", "Arena"), AEWToolUI::MakeFields({
			AEWToolUI::ShowIf([this]() { return !IsEditing(); }, AEWToolUI::MakeRow(LOCTEXT("Template", "Template"),
				SAssignNew(TemplateBox, SComboBox<TSharedPtr<FArenaTemplateItem>>)
				.OptionsSource(&AllTemplates)
				.OnGenerateWidget_Lambda([](TSharedPtr<FArenaTemplateItem> Item) { return SNew(STextBlock).Text(FText::FromString(Item->Name)).ToolTipText(FText::FromString(Item->Package)); })
				.OnSelectionChanged_Lambda([this](TSharedPtr<FArenaTemplateItem> Item, ESelectInfo::Type) { if (Item.IsValid()) { Selected = Item; } })
				[
					SNew(STextBlock).Text_Lambda([this]() { return Selected.IsValid() ? FText::FromString(Selected->Name) : LOCTEXT("NoTemplate", "None"); })
				],
				LOCTEXT("TemplateTip", "Arena to copy."))),
			AEWToolUI::MakeRow(LOCTEXT("Name", "Name"),
				AEWToolUI::EnableIf([this]() { return !IsEditing(); }, AEWToolUI::MakeTextField(&Name)),
				LOCTEXT("NameTip", "Used in the map name. No spaces.")),
			AEWToolUI::MakeRow(FText::GetEmpty(),
				SNew(STextBlock)
				.Text(this, &SArenaMakerPanel::GetPreviewText)
				.ColorAndOpacity_Lambda([this]() { return IdProblem() ? FSlateColor(FLinearColor::Red) : FSlateColor::UseSubduedForeground(); })),
			AEWToolUI::MakeRow(LOCTEXT("Display", "Display name"), AEWToolUI::MakeTextField(&DisplayName),
				LOCTEXT("DisplayTip", "Name in the game. Empty = same as the name.")) })) };
	Window.Advanced = AEWToolUI::MakeFields({
			AEWToolUI::MakeRow(LOCTEXT("ArenaId", "Arena ID"),
				AEWToolUI::EnableIf([this]() { return bRegister && !IsEditing(); }, AEWToolUI::MakeIdField(&ArenaId, [this]() { NextId = UAEWArenaTools::GetNextArenaId(); if (NextId >= 0) { ArenaId = NextId; } })),
				LOCTEXT("ArenaIdTip", "0 to 254. The map is saved as <ID>_<name>.")),
			AEWToolUI::ShowIf([this]() { return !IsEditing(); }, AEWToolUI::MakeRow(LOCTEXT("Folder", "Parent folder"), AEWToolUI::MakeTextField(&ParentFolder),
				LOCTEXT("FolderTip", "A sub-folder named after the map is created here."))),
			AEWToolUI::ShowIf([this]() { return !IsEditing(); }, AEWToolUI::MakeRow(LOCTEXT("Register", "Register"), AEWToolUI::MakeCheck(&bRegister),
				LOCTEXT("RegisterTip", "Add the enum entry, arena row and unlock row."))),
			AEWToolUI::ShowIf([this]() { return !IsEditing(); }, AEWToolUI::MakeRow(LOCTEXT("Label", "Asset label"), AEWToolUI::MakeCheck(&bCreateLabel),
				LOCTEXT("LabelTip", "Make a label, so the arena's maps are packaged."))) });
	Window.Packaging = Packaging;
	Window.Settings = GetMutableDefault<UAEWArenaMakerSettings>();
	Window.Log = &LogText;
	ChildSlot[ AEWToolUI::MakeToolWindow(Window) ];

	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
	AddedHandle = AR.OnAssetAdded().AddSP(this, &SArenaMakerPanel::OnAssetChanged);
	RemovedHandle = AR.OnAssetRemoved().AddSP(this, &SArenaMakerPanel::OnAssetChanged);
	RenamedHandle = AR.OnAssetRenamed().AddSP(this, &SArenaMakerPanel::OnAssetRenamed);

	Refresh();
	AddLog(TEXT("Pick a template, name the arena, then Make arena. To change one, click it in the list."));
}

void SArenaMakerPanel::OnAssetChanged(const FAssetData&)
{
	QueueRefresh();
}

void SArenaMakerPanel::OnAssetRenamed(const FAssetData&, const FString&)
{
	QueueRefresh();
}

void SArenaMakerPanel::QueueRefresh()
{
	bRefreshPending = true;
	RefreshAt = FPlatformTime::Seconds() + 1.0;
}

void SArenaMakerPanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	if (!bRefreshPending || FPlatformTime::Seconds() < RefreshAt || UAEWArenaTools::IsBusy())
	{
		return;
	}
	if (FModuleManager::GetModuleChecked<FAssetRegistryModule>("AssetRegistry").Get().IsLoadingAssets())
	{
		return;
	}
	bRefreshPending = false;
	Refresh(true);
}

SArenaMakerPanel::~SArenaMakerPanel()
{
	if (LogCapture.IsValid() && GLog)
	{
		GLog->RemoveOutputDevice(LogCapture.Get());
	}
	if (FModuleManager::Get().IsModuleLoaded("AssetRegistry"))
	{
		IAssetRegistry& AR = FModuleManager::GetModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		AR.OnAssetAdded().Remove(AddedHandle);
		AR.OnAssetRemoved().Remove(RemovedHandle);
		AR.OnAssetRenamed().Remove(RenamedHandle);
	}
}

void SArenaMakerPanel::Refresh(bool bQuiet)
{
	const int32 OldTemplates = AllTemplates.Num();
	const int32 OldArenas = Arenas.Num();
	const int32 OldNext = NextId;
	const FString SelectedPackage = Selected.IsValid() ? Selected->Package : FString();
	AllTemplates.Reset();
	for (const FString& Pkg : UAEWArenaTools::FindTemplates())
	{
		TSharedPtr<FArenaTemplateItem> Item = MakeShared<FArenaTemplateItem>();
		Item->Package = Pkg;
		Item->Name = FPackageName::GetShortName(Pkg);
		Item->Folder = FPackageName::GetLongPackagePath(Pkg);
		AllTemplates.Add(Item);
	}
	UAEWArenaTools::GetArenaList(Arenas);
	NextId = UAEWArenaTools::GetNextArenaId();
	if (!IsEditing() && NextId >= 0 && (!UAEWArenaTools::IsArenaIdFree(ArenaId) || ArenaId < NextId))
	{
		ArenaId = NextId;
	}
	CheckedId = -1;
	if (IsEditing())
	{
		int32 Id = 0;
		FString Shown;
		if (!UAEWArenaTools::ReadArena(EditedMap, Id, Shown))
		{
			EditedMap.Reset();
		}
	}
	Selected.Reset();
	for (const TSharedPtr<FArenaTemplateItem>& Item : AllTemplates)
	{
		if (Item->Package == SelectedPackage)
		{
			Selected = Item;
		}
	}
	if (!Selected.IsValid() && AllTemplates.Num() > 0)
	{
		Selected = AllTemplates[0];
	}
	TemplateBox->RefreshOptions();
	TArray<FMadeItem> Items;
	for (const FAEWArenaListEntry& Arena : Arenas)
	{
		FString Map = Arena.LevelName;
		Map.Split(TEXT("."), &Map, nullptr);
		int32 Id = 0;
		FString Shown;
		if (UAEWArenaTools::ReadArena(Map, Id, Shown))
		{
			Items.Add({ Map, { FString::FromInt(Id), Shown, FPackageName::GetShortName(Map) } });
		}
	}
	List->SetItems(Items);
	List->Select(EditedMap);
	if (!bQuiet || OldTemplates != AllTemplates.Num() || OldArenas != Arenas.Num() || OldNext != NextId)
	{
		AddLog(FString::Printf(TEXT("%d templates, %d arenas, next free arena ID %d."), AllTemplates.Num(), Arenas.Num(), NextId));
	}
}

void SArenaMakerPanel::Create()
{
	if (!Selected.IsValid())
	{
		return;
	}
	AddLog(TEXT("---- create ") + MapName() + TEXT(" from ") + Selected->Name);
	const FString Result = UAEWArenaTools::CreateArenaFromTemplate(Selected->Package, ParentFolder.TrimStartAndEnd(), Name,
		bCreateLabel, ChunkId, false, true, bRegister, DisplayName.TrimStartAndEnd(), bRegister ? ArenaId : -1);
	AddLog(Result.IsEmpty() ? TEXT("Failed - see errors above.") : TEXT("Done: ") + Result);
	if (!Result.IsEmpty())
	{
		ChunkId = 0;
	}
	Refresh();
	if (!Result.IsEmpty() && bRegister)
	{
		EditMap(Result);
	}
}

void SArenaMakerPanel::StartNew()
{
	EditedMap.Reset();
	Name = TEXT("MyArena");
	DisplayName.Reset();
	ChunkId = 0;
	List->Select(FString());
	if (NextId >= 0)
	{
		ArenaId = NextId;
	}
}

void SArenaMakerPanel::EditAsset(const FAssetData& Asset)
{
	EditMap(Asset.PackageName.ToString());
}

void SArenaMakerPanel::EditMap(const FString& Map)
{
	int32 Id = 0;
	FString Shown;
	if (!UAEWArenaTools::ReadArena(Map, Id, Shown))
	{
		AddLog(FString::Printf(TEXT("%s isn't an arena you made."), *FPackageName::GetShortName(Map)));
		return;
	}
	EditedMap = Map;
	Name = FPackageName::GetShortName(Map);
	DisplayName = Shown;
	ArenaId = Id;
	ChunkId = 0;
	List->Select(Map);
	AddLog(TEXT("---- edit ") + Name);
}

void SArenaMakerPanel::SaveArena()
{
	AddLog(TEXT("---- save ") + Name);
	const FString Map = EditedMap;
	AddLog(UAEWArenaTools::SetArenaDisplayName(Map, DisplayName.TrimStartAndEnd()) ? TEXT("Done.") : TEXT("Failed - see errors above."));
	int32 Id = 0;
	UAEWArenaTools::ReadArena(Map, Id, DisplayName);
	Refresh(true);
}

void SArenaMakerPanel::OpenMap()
{
	FString File;
	if (GEditor->PlayWorld || !FPackageName::DoesPackageExist(EditedMap, nullptr, &File))
	{
		return;
	}
	if (FEditorFileUtils::SaveDirtyPackages(true, true, false))
	{
		FEditorFileUtils::LoadMap(File, false, true);
	}
}

void SArenaMakerPanel::AddLog(const FString& Line)
{
	LogText += Line + TEXT("\n");
}

bool SArenaMakerPanel::IdProblem() const
{
	if (!bRegister || IsEditing())
	{
		return false;
	}
	if (ArenaId != CheckedId)
	{
		CheckedId = ArenaId;
		bCheckedFree = UAEWArenaTools::IsArenaIdFree(ArenaId);
	}
	return !bCheckedFree;
}

FString SArenaMakerPanel::MapName() const
{
	return bRegister ? UAEWArenaTools::MakeArenaMapName(ArenaId, Name) : Name.TrimStartAndEnd();
}

FText SArenaMakerPanel::GetPreviewText() const
{
	if (IsEditing())
	{
		return FText::Format(LOCTEXT("EditedMap", "Map: {0}"), FText::FromString(FPackageName::GetShortName(EditedMap)));
	}
	if (IdProblem())
	{
		return FText::Format(LOCTEXT("IdUsed", "Arena ID {0} is already used"), FText::AsNumber(ArenaId));
	}
	return FText::Format(LOCTEXT("MapName", "Map name: {0}"), FText::FromString(MapName()));
}

FText SArenaMakerPanel::GetStatusText() const
{
	return IsEditing() ? FText::FromString(TEXT("Editing arena ") + FPackageName::GetShortName(EditedMap)) : LOCTEXT("StatusNew", "New arena");
}

#undef LOCTEXT_NAMESPACE
