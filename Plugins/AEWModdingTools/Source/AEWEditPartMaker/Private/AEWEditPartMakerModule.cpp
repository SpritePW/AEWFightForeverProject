#include "Modules/ModuleManager.h"
#include "Engine/SkeletalMesh.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Application/SlateApplication.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "EditPartMakerCore.h"
#include "SEditPartMaker.h"
#include "OldModImporter.h"
#include "CustomModel.h"
#include "ModelCloth.h"
#include "AEWTableUtils.h"
#include "AEWToolUI.h"
#include "AssetRegistryModule.h"

#define LOCTEXT_NAMESPACE "AEWEditPartMaker"

static const FName EditPartMakerTabName(TEXT("AEWEditPartMaker"));

class FAEWEditPartMakerModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(EditPartMakerTabName,
			FOnSpawnTab::CreateRaw(this, &FAEWEditPartMakerModule::SpawnTab))
			.SetDisplayName(LOCTEXT("TabTitle", "Edit Part Maker"))
			.SetTooltipText(LOCTEXT("TabTip", "Make new CAW parts"))
			.SetMenuType(ETabSpawnerMenuType::Hidden);

		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FAEWEditPartMakerModule::RegisterMenus));

		if (!IsRunningCommandlet())
		{
			ModelCloth::Startup();
			IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
			if (Registry.IsLoadingAssets())
			{
				FilesLoaded = Registry.OnFilesLoaded().AddRaw(this, &FAEWEditPartMakerModule::MakeSharedMaterials);
			}
			else
			{
				MakeSharedMaterials();
			}
		}
	}

	virtual void ShutdownModule() override
	{
		ModelCloth::Shutdown();
		RemoveFilesLoaded();
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
		if (FSlateApplication::IsInitialized())
		{
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(EditPartMakerTabName);
		}
	}

private:
	void MakeSharedMaterials()
	{
		RemoveFilesLoaded();
		TArray<FString> Lines;
		OldModImporter::MakeSharedMaterials(Lines);
		CustomModel::MakeShared(Lines);
		for (const FString& Line : Lines)
		{
			UE_LOG(LogAEWEditPartMaker, Display, TEXT("%s"), *Line);
		}
	}

	void RemoveFilesLoaded()
	{
		if (FilesLoaded.IsValid())
		{
			if (FAssetRegistryModule* Module = FModuleManager::GetModulePtr<FAssetRegistryModule>("AssetRegistry"))
			{
				Module->Get().OnFilesLoaded().Remove(FilesLoaded);
			}
			FilesLoaded.Reset();
		}
	}

	TSharedRef<SDockTab> SpawnTab(const FSpawnTabArgs&)
	{
		TSharedRef<SEditPartMaker> Panel = SNew(SEditPartMaker);
		Panel_ = Panel;
		return SNew(SDockTab).TabRole(ETabRole::NomadTab)[Panel];
	}

	void RegisterMenus()
	{
		FToolMenuOwnerScoped OwnerScoped(this);

		AEWMenus::AddEntry(FString(), AEWMenus::ToolsSection(), 1, "OpenAEWEditPartMaker",
			LOCTEXT("OpenLabel", "Edit Part Maker"),
			LOCTEXT("OpenTip", "Make new CAW parts"),
			FUIAction(FExecuteAction::CreateLambda([]() { FGlobalTabmanager::Get()->TryInvokeTab(EditPartMakerTabName); })));

		TArray<FName> Classes = { USkeletalMesh::StaticClass()->GetFName() };
		const FName PartsAsset = EditPartMaker::PartsAssetClass();
		if (!PartsAsset.IsNone())
		{
			Classes.Add(PartsAsset);
		}
		AEWToolUI::AddAssetEntry(Classes, "AEWMakePart", LOCTEXT("EditLabel", "Edit in Edit Part Maker"),
			LOCTEXT("EditTip", "Edit the part that uses this asset, or make one from a mesh."), nullptr,
			[this](const FAssetData& Asset) { AEWToolUI::EditIn(EditPartMakerTabName, Panel_, Asset); });
	}

	FDelegateHandle FilesLoaded;
	TWeakPtr<SEditPartMaker> Panel_;
};

IMPLEMENT_MODULE(FAEWEditPartMakerModule, AEWEditPartMaker)

#undef LOCTEXT_NAMESPACE
