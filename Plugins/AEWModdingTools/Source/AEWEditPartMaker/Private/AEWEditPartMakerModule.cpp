#include "Modules/ModuleManager.h"
#include "ContentBrowserMenuContexts.h"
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
		if (PendingMesh.IsValid())
		{
			Panel->SetMesh(PendingMesh.Get());
			PendingMesh.Reset();
		}
		return SNew(SDockTab).TabRole(ETabRole::NomadTab)[Panel];
	}

	void OpenWith(USkeletalMesh* Mesh)
	{
		PendingMesh = Mesh;
		FGlobalTabmanager::Get()->TryInvokeTab(EditPartMakerTabName);
		if (TSharedPtr<SEditPartMaker> Panel = Panel_.Pin())
		{
			if (PendingMesh.IsValid())
			{
				Panel->SetMesh(PendingMesh.Get());
			}
		}
		PendingMesh.Reset();
	}

	void RegisterMenus()
	{
		FToolMenuOwnerScoped OwnerScoped(this);

		AEWMenus::AddEntry(FString(), AEWMenus::ToolsSection(), 1, "OpenAEWEditPartMaker",
			LOCTEXT("OpenLabel", "Edit Part Maker"),
			LOCTEXT("OpenTip", "Make new CAW parts"),
			FUIAction(FExecuteAction::CreateLambda([]() { FGlobalTabmanager::Get()->TryInvokeTab(EditPartMakerTabName); })));

		if (UToolMenu* AssetMenu = UToolMenus::Get()->ExtendMenu("ContentBrowser.AssetContextMenu.SkeletalMesh"))
		{
			FToolMenuSection& Section = AssetMenu->FindOrAddSection("GetAssetActions");
			Section.AddDynamicEntry("AEWMakePart", FNewToolMenuSectionDelegate::CreateLambda([this](FToolMenuSection& InSection)
			{
				const UContentBrowserAssetContextMenuContext* Context = InSection.FindContext<UContentBrowserAssetContextMenuContext>();
				if (!Context)
				{
					return;
				}
				TWeakObjectPtr<USkeletalMesh> Mesh;
				for (const TWeakObjectPtr<UObject>& Object : Context->SelectedObjects)
				{
					if (USkeletalMesh* Candidate = Cast<USkeletalMesh>(Object.Get()))
					{
						Mesh = Candidate;
						break;
					}
				}
				if (!Mesh.IsValid())
				{
					return;
				}
				InSection.AddMenuEntry("AEWMakePart",
					LOCTEXT("MakeLabel", "Make AEW edit part..."),
					LOCTEXT("MakeTip", "Open the Edit Part Maker with this mesh"),
					FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([this, Mesh]() { OpenWith(Mesh.Get()); })));
			}));
		}
	}

	FDelegateHandle FilesLoaded;
	TWeakPtr<SEditPartMaker> Panel_;
	TWeakObjectPtr<USkeletalMesh> PendingMesh;
};

IMPLEMENT_MODULE(FAEWEditPartMakerModule, AEWEditPartMaker)

#undef LOCTEXT_NAMESPACE
