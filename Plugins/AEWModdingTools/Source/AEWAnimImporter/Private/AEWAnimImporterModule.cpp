#include "Modules/ModuleManager.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Application/SlateApplication.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "AnimImporterCore.h"
#include "SAnimImporter.h"
#include "AEWTableUtils.h"
#include "AEWToolUI.h"
#include "AssetData.h"

#define LOCTEXT_NAMESPACE "AEWAnimImporter"

static const FName AnimImporterTabName(TEXT("AEWAnimImporter"));

class FAEWAnimImporterModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(AnimImporterTabName,
			FOnSpawnTab::CreateRaw(this, &FAEWAnimImporterModule::SpawnTab))
			.SetDisplayName(LOCTEXT("TabTitle", "Move Maker"))
			.SetTooltipText(LOCTEXT("TabTip", "Make moves from .fbx animations."))
			.SetMenuType(ETabSpawnerMenuType::Hidden);

		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FAEWAnimImporterModule::RegisterMenus));
	}

	virtual void ShutdownModule() override
	{
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
		if (FSlateApplication::IsInitialized())
		{
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(AnimImporterTabName);
		}
	}

private:
	TSharedRef<SDockTab> SpawnTab(const FSpawnTabArgs&)
	{
		TSharedRef<SAnimImporter> Made = SNew(SAnimImporter);
		Panel = Made;
		return SNew(SDockTab).TabRole(ETabRole::NomadTab)[ Made ];
	}

	void RegisterMenus()
	{
		FToolMenuOwnerScoped OwnerScoped(this);
		AEWMenus::AddEntry(FString(), AEWMenus::ToolsSection(), 2, "OpenAEWAnimImporter",
			LOCTEXT("OpenLabel", "Move Maker"),
			LOCTEXT("OpenTip", "Make moves from .fbx animations."),
			FUIAction(FExecuteAction::CreateLambda([]() { FGlobalTabmanager::Get()->TryInvokeTab(AnimImporterTabName); })));
		AEWToolUI::AddAssetEntry({ TEXT("AnimMontage"), TEXT("AnimSequence") }, "AEWEditMove",
			LOCTEXT("EditLabel", "Edit in Move Maker"), LOCTEXT("EditTip", "Change this animation and its move."),
			[](const FAssetData& Asset) { return AnimImporter::IsMade(Asset); },
			[this](const FAssetData& Asset) { AEWToolUI::EditIn(AnimImporterTabName, Panel, Asset); });
	}

	TWeakPtr<SAnimImporter> Panel;
};

IMPLEMENT_MODULE(FAEWAnimImporterModule, AEWAnimImporter)

#undef LOCTEXT_NAMESPACE
