#include "Modules/ModuleManager.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Application/SlateApplication.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "SEntranceMaker.h"
#include "AEWTableUtils.h"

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
		return SNew(SDockTab).TabRole(ETabRole::NomadTab)[ SNew(SEntranceMaker) ];
	}

	void RegisterMenus()
	{
		FToolMenuOwnerScoped OwnerScoped(this);
		AEWMenus::AddEntry(FString(), AEWMenus::ToolsSection(), 2, "OpenAEWEntranceMaker",
			LOCTEXT("OpenLabel", "Entrance Maker"),
			LOCTEXT("OpenTip", "Turn an entrance FBX into a playable entrance"),
			FUIAction(FExecuteAction::CreateLambda([]() { FGlobalTabmanager::Get()->TryInvokeTab(EntranceMakerTabName); })));
	}
};

IMPLEMENT_MODULE(FAEWEntranceMakerModule, AEWEntranceMaker)

#undef LOCTEXT_NAMESPACE
