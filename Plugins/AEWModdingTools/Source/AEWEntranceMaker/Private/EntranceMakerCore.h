#pragma once

#include "CoreMinimal.h"
#include "EntranceCameras.h"

class UAnimSequence;
class UDataTable;
class ULevelSequence;
struct FAEWDeletePlan;

DECLARE_LOG_CATEGORY_EXTERN(LogAEWEntranceMaker, Log, All);

struct FEntranceRequest
{
	FString FbxFile;
	FString DisplayName;
	FString ShortName;
	int32 EntranceID = 0;
	int32 UnlockID = 0;
	FVector Location = FVector(2437.f, 0.f, 87.f);
	float Yaw = 180.f;
	FString TemplateSequence;
	int32 ChunkID = 0;
	bool bOverwrite = false;
	bool bEditing = false;
	bool bOwnNames = true;
	FEntranceCameras Cameras;
};

struct FEntranceSidecar
{
	bool bValid = false;
	FString Name;
	float StartX = 0.f;
	float StartY = 0.f;
	float StartZ = 87.f;
	float Yaw = 180.f;
	float Seconds = 0.f;
	FString Sections;
};

struct FEntranceMakerTables
{
	UDataTable* Entrance = nullptr;
	UDataTable* BaseEntrance = nullptr;
	UDataTable* Unlock = nullptr;
	UDataTable* BaseUnlock = nullptr;

	bool IsUsable() const { return Entrance && Unlock; }
};

namespace EntranceMaker
{
	FEntranceMakerTables LoadTables(TArray<FString>& OutErrors);

	void SuggestIds(const FEntranceMakerTables& Tables, int32& OutEntranceID, int32& OutUnlockID);

	FEntranceSidecar ReadSidecar(const FString& FbxFile);

	FString CleanShortName(const FString& In);

	FString FolderFor(const FEntranceRequest& Request);

	FString AssetBase(const FEntranceRequest& Request);

	void Validate(const FEntranceMakerTables& Tables, const FEntranceRequest& Request, TArray<FString>& OutErrors, TArray<FString>& OutWarnings);

	bool MakeEntrance(const FEntranceMakerTables& Tables, const FEntranceRequest& Request, TArray<FString>& OutLog);

	FString Folder();

	FName FindEntrance(const FEntranceMakerTables& Tables, FName Package);

	bool ReadEntrance(const FEntranceMakerTables& Tables, FName Row, FEntranceRequest& OutRequest);

	TArray<FName> MadeEntrances(const FEntranceMakerTables& Tables);

	bool SaveFields(const FEntranceMakerTables& Tables, const FEntranceRequest& Request, TArray<FString>& OutLog);

	bool PlanDelete(const FEntranceMakerTables& Tables, FName Row, FAEWDeletePlan& OutPlan, TArray<FString>& OutLog);

	void LoadAssets(const FEntranceMakerTables& Tables, FName Row, UAnimSequence*& OutAnim, ULevelSequence*& OutSequence);

	bool FitSequence(ULevelSequence* Sequence, float Seconds, bool bStretch, float FadeOutSeconds, TArray<FString>& OutLog);
}
