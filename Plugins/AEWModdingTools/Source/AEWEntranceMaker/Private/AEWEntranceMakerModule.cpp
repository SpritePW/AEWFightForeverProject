#include "Modules/ModuleManager.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Application/SlateApplication.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "SEntranceMaker.h"
#include "EntranceMakerCore.h"
#include "AEWTableUtils.h"
#include "AEWToolUI.h"
#include "AssetData.h"

#define LOCTEXT_NAMESPACE "AEWEntranceMaker"

static const FName EntranceMakerTabName(TEXT("AEWEntranceMaker"));

class FAEWEntranceMakerModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(EntranceMakerTabName,
			FOnSpawnTab::CreateRaw(this, &FAEWEntranceMakerModule::SpawnTab))
			.SetDisplayName(LOCTEXT("TabTitle", "Entrance Maker"))
			.SetTooltipText(LOCTEXT("TabTip", "Turn an entrance FBX into a playable entrance"))
			.SetMenuType(ETabSpawnerMenuType::Hidden);

		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FAEWEntranceMakerModule::RegisterMenus));
	}

	virtual void ShutdownModule() override
	{
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
		if (FSlateApplication::IsInitialized())
		{
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(EntranceMakerTabName);
		}
	}

private:
	TSharedRef<SDockTab> SpawnTab(const FSpawnTabArgs&)
	{
		TSharedRef<SEntranceMaker> Made = SNew(SEntranceMaker);
		Panel = Made;
		return SNew(SDockTab).TabRole(ETabRole::NomadTab)[ Made ];
	}

	void RegisterMenus()
	{
		FToolMenuOwnerScoped OwnerScoped(this);
		AEWMenus::AddEntry(FString(), AEWMenus::ToolsSection(), 3, "OpenAEWEntranceMaker",
			LOCTEXT("OpenLabel", "Entrance Maker"),
			LOCTEXT("OpenTip", "Turn an entrance FBX into a playable entrance"),
			FUIAction(FExecuteAction::CreateLambda([]() { FGlobalTabmanager::Get()->TryInvokeTab(EntranceMakerTabName); })));
		AEWToolUI::AddAssetEntry({ TEXT("LevelSequence"), TEXT("AnimMontage"), TEXT("AnimSequence") }, "AEWEditEntrance",
			LOCTEXT("EditLabel", "Edit in Entrance Maker"), LOCTEXT("EditTip", "Change the entrance that uses this asset."),
			[](const FAssetData& Asset) { return Asset.PackageName.ToString().StartsWith(EntranceMaker::Folder() + TEXT("/")); },
			[this](const FAssetData& Asset) { AEWToolUI::EditIn(EntranceMakerTabName, Panel, Asset); });
	}

	TWeakPtr<SEntranceMaker> Panel;
};

IMPLEMENT_MODULE(FAEWEntranceMakerModule, AEWEntranceMaker)

#undef LOCTEXT_NAMESPACE
