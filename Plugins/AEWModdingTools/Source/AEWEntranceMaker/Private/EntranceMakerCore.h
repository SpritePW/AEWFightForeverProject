#pragma once

#include "CoreMinimal.h"
#include "EntranceCameras.h"

class UAnimSequence;
class UDataTable;
class ULevelSequence;
struct FAEWDeletePlan;

DECLARE_LOG_CATEGORY_EXTERN(LogAEWEntranceMaker, Log, All);

enum class EEntranceKind : uint8
{
	Single,
	Tag,
	Trios
};

struct FEntranceRequest
{
	static const int32 MaxWrestlers = 3;

	bool bVictory = false;
	bool bMen = true;
	bool bWomen = true;
	bool bNormalMatches = true;
	bool bTitleMatches = false;
	EEntranceKind Kind = EEntranceKind::Single;
	EEntranceKind SavedKind = EEntranceKind::Single;
	FString FbxFiles[MaxWrestlers];
	FVector Offsets[MaxWrestlers] = { FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector };
	FVector SavedOffsets[MaxWrestlers] = { FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector };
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

	int32 Wrestlers() const { return int32(Kind) + 1; }
	bool HasFiles() const;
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
	UDataTable* Victory = nullptr;
	UDataTable* BaseVictory = nullptr;

	bool IsUsable() const { return Entrance && Unlock; }
};

namespace EntranceMaker
{
	FEntranceMakerTables LoadTables(TArray<FString>& OutErrors);

	void SuggestIds(const FEntranceMakerTables& Tables, bool bVictory, int32& OutEntranceID, int32& OutUnlockID);

	FEntranceSidecar ReadSidecar(const FString& FbxFile);

	FString CleanShortName(const FString& In);

	FString FolderFor(const FEntranceRequest& Request);

	FString AssetBase(const FEntranceRequest& Request, int32 Wrestler = 0);

	FString KindName(EEntranceKind Kind);

	FVector ReadOffset(const UAnimSequence* Anim);

	void Validate(const FEntranceMakerTables& Tables, const FEntranceRequest& Request, TArray<FString>& OutErrors, TArray<FString>& OutWarnings);

	bool MakeEntrance(const FEntranceMakerTables& Tables, const FEntranceRequest& Request, TArray<FString>& OutLog);

	FString Folder(bool bVictory = false);

	FName RowOf(const FEntranceRequest& Request);

	FName FindEntrance(const FEntranceMakerTables& Tables, FName Package);

	bool ReadEntrance(const FEntranceMakerTables& Tables, FName Row, FEntranceRequest& OutRequest);

	TArray<FName> MadeEntrances(const FEntranceMakerTables& Tables);

	bool SaveFields(const FEntranceMakerTables& Tables, const FEntranceRequest& Request, TArray<FString>& OutLog);

	bool PlanDelete(const FEntranceMakerTables& Tables, FName Row, FAEWDeletePlan& OutPlan, TArray<FString>& OutLog);

	void LoadAssets(const FEntranceMakerTables& Tables, FName Row, TArray<UAnimSequence*>& OutAnims, ULevelSequence*& OutSequence);

	bool FitSequence(ULevelSequence* Sequence, float Seconds, bool bStretch, float FadeOutSeconds, TArray<FString>& OutLog);
}
