#pragma once

#include "CoreMinimal.h"

#include "MoveMaker.h"

class UAnimMontage;
class UObject;
struct FAssetData;
struct FAEWDeletePlan;

DECLARE_LOG_CATEGORY_EXTERN(LogAEWAnimImporter, Log, All);

struct FAnimEventPick
{
	int32 Frame = -1;
	FString NotifyClass;
};

struct FAnimImportRequest
{
	FString SetName;
	FString AssetName;
	bool bOverwrite = false;
	int32 Fps = 30;
	bool bRootMotion = true;
	float PlayRate = 1.f;
	bool bLoop = false;
	float BlendIn = 0.15f;
	float BlendOut = 99.f;
	FString NotifySource;
	FAnimEventPick Hit;
	bool bCopySounds = true;
	TArray<FMoveSound> Sounds;
	int32 ChunkID = 0;
	bool bAddMove = false;
	int32 MoveTemplate = 0;
	FString MoveName;
	int32 MoveId = 0;
	int32 UnlockId = 0;
	int32 ReversalHitFrame = -1;
	FString PartFiles[EMoveRole::Count];
	TWeakObjectPtr<UAnimMontage> Existing[EMoveRole::Count];

	FAnimImportRequest();
};

struct FAnimEdit
{
	int32 MoveId = 0;
	FAnimImportRequest Before;
	TArray<TWeakObjectPtr<UAnimMontage>> Montages;

	bool IsValid() const { return Montages.Num() > 0; }
};

namespace AnimImporter
{
	int32 RoleOf(const FString& File);

	bool IsMade(const FAssetData& Asset);

	bool Read(const FAssetData& Asset, FAnimEdit& OutEdit, FAnimImportRequest& OutRequest, TArray<FString>& Log);

	TArray<FMoveSound> CopiedSounds(const FAnimEdit& Edit, const FAnimImportRequest& Request);

	bool Save(const FAnimEdit& Edit, const FAnimImportRequest& Request, bool bFilesPicked, TArray<FString>& Log);

	bool PlanDelete(const FAnimEdit& Edit, FAEWDeletePlan& OutPlan, TArray<FString>& Log);

	FString FolderFor(const FAnimImportRequest& Request);

	FString LabelFor(const FAnimImportRequest& Request);

	FString CleanName(const FString& In);

	bool Import(const TArray<FString>& Files, const FAnimImportRequest& Request, TArray<UObject*>& OutAssets, TArray<FString>& Log);
}
