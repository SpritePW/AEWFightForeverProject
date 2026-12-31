#include "AEWSeatedCrowd.h"
#include "AEWPackaging.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetImportTask.h"
#include "AssetToolsModule.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Factories/FbxAnimSequenceImportData.h"
#include "Factories/FbxFactory.h"
#include "Factories/FbxImportUI.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#define LOCTEXT_NAMESPACE "AEWSeatedCrowd"

namespace
{
	const TCHAR* SeatedFolder = TEXT("/Game/GameData/Resources/Models/AudienceSeated");
	const TCHAR* SeatedLabel = TEXT("/Game/GameData/Resources/Models/AudienceSeated/PAL_SeatedCrowd");
	const TCHAR* CrowdSkeleton = TEXT("/Game/GameData/Resources/Models/Audience/CM_001/SM_CM_001_Skeleton");

	UAnimSequence* LoadClip(const FString& PackageName)
	{
		if (!FPackageName::DoesPackageExist(PackageName) && !FindPackage(nullptr, *PackageName))
		{
			return nullptr;
		}
		return LoadObject<UAnimSequence>(nullptr, *(PackageName + TEXT(".") + FPackageName::GetShortName(PackageName)), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	UAnimSequence* ImportClip(const FString& File, const FString& Name, USkeleton* Skeleton)
	{
		UPackage* SkeletonPackage = Skeleton->GetOutermost();
		const bool bWasDirty = SkeletonPackage->IsDirty();

		TStrongObjectPtr<UFbxFactory> Factory(NewObject<UFbxFactory>());
		TStrongObjectPtr<UFbxImportUI> Options(NewObject<UFbxImportUI>());
		Options->bAutomatedImportShouldDetectType = false;
		Options->MeshTypeToImport = FBXIT_Animation;
		Options->OriginalImportType = FBXIT_Animation;
		Options->bImportAsSkeletal = true;
		Options->bImportMesh = false;
		Options->bImportAnimations = true;
		Options->bImportMaterials = false;
		Options->bImportTextures = false;
		Options->bCreatePhysicsAsset = false;
		Options->Skeleton = Skeleton;
		Options->AnimSequenceImportData->bConvertScene = true;

		TStrongObjectPtr<UAssetImportTask> Task(NewObject<UAssetImportTask>());
		Task->Filename = File;
		Task->DestinationPath = SeatedFolder;
		Task->DestinationName = Name;
		Task->bAutomated = true;
		Task->bReplaceExisting = true;
		Task->bSave = false;
		Task->Factory = Factory.Get();
		Task->Options = Options.Get();
		FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().ImportAssetTasks({ Task.Get() });

		SkeletonPackage->SetDirtyFlag(bWasDirty);
		return LoadClip(FString(SeatedFolder) / Name);
	}
}

bool AEWSeatedCrowd::Get(FClips& Out, TArray<FString>& Log)
{
	Out = FClips();
	USkeleton* Skeleton = LoadObject<USkeleton>(nullptr, *(FString(CrowdSkeleton) + TEXT(".") + FPackageName::GetShortName(CrowdSkeleton)), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Skeleton)
	{
		Log.Add(FString::Printf(TEXT("The crowd's skeleton is missing: %s. Import an arena template first; it brings the crowd along."), CrowdSkeleton));
		return false;
	}
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("AEWModdingTools"));
	const FString Source = Plugin.IsValid() ? FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / TEXT("Resources/SeatedCrowd")) : FString();
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Source / TEXT("A_Seated_*.fbx")), true, false);
	Files.Sort();
	if (Files.Num() == 0)
	{
		Log.Add(TEXT("The seated clips are missing from the plugin: Resources/SeatedCrowd."));
		return false;
	}

	FScopedSlowTask Slow(Files.Num(), LOCTEXT("Making", "Preparing the seated crowd..."));
	Slow.MakeDialogDelayed(0.5f);
	TArray<UObject*> Assets;
	TArray<UPackage*> ToSave;
	for (const FString& File : Files)
	{
		Slow.EnterProgressFrame(1.f);
		const FString Name = FPaths::GetBaseFilename(File);
		UAnimSequence* Clip = LoadClip(FString(SeatedFolder) / Name);
		if (!Clip)
		{
			Clip = ImportClip(Source / File, Name, Skeleton);
			if (!Clip || Clip->SequenceLength < 1.f)
			{
				Log.Add(FString::Printf(TEXT("%s did not import; see the Output Log."), *File));
				continue;
			}
			ToSave.AddUnique(Clip->GetOutermost());
		}
		Assets.Add(Clip);
		(Name.EndsWith(TEXT("_T")) ? Out.Stands : Out.Chairs).Add(Clip);
	}
	Out.Skeleton = Skeleton;
	if (Assets.Num() > 0 && (ToSave.Num() > 0 || !AEWPackaging::IsEssentialLabel(SeatedLabel) || !FPackageName::DoesPackageExist(SeatedLabel)))
	{
		Log.Add(FString::Printf(TEXT("Seated crowd: %d new clip(s) in %s. They belong to Essentials: run Package Default Essentials before you play an arena that uses them."), ToSave.Num(), SeatedFolder));
		AEWPackaging::AddToEssentials(SeatedLabel, Assets, ToSave, &Log);
	}
	if (ToSave.Num() > 0)
	{
		UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
	}
	return Out.Chairs.Num() > 0 && Out.Stands.Num() > 0;
}

bool AEWSeatedCrowd::CanSit(const USkeletalMesh* Mesh, const FClips& Clips)
{
	const USkeleton* Skeleton = Clips.Skeleton.Get();
	return Mesh && Skeleton && Mesh->GetSkeleton() == Skeleton;
}

void AEWSeatedCrowd::Pose(USkeletalMeshComponent* Component, UAnimSequence* Clip, float Share)
{
	Component->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Component->SetAnimation(Clip);
	if (Clip)
	{
		Component->SetPosition(Share * Clip->SequenceLength, false);
	}
	Component->TickAnimation(0.f, false);
	Component->RefreshBoneTransforms();
}

void AEWSeatedCrowd::Play(USkeletalMeshComponent* Component, UAnimSequence* Clip, float Share, float Rate)
{
	Component->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Component->AnimationData.AnimToPlay = Clip;
	Component->AnimationData.bSavedLooping = true;
	Component->AnimationData.bSavedPlaying = true;
	Component->AnimationData.SavedPosition = Clip ? Share * Clip->SequenceLength : 0.f;
	Component->AnimationData.SavedPlayRate = Rate;
	Component->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	Component->bEnableUpdateRateOptimizations = true;
	Component->SetCollisionProfileName(TEXT("NoCollision"));
	Component->SetCastShadow(false);
}

#undef LOCTEXT_NAMESPACE
