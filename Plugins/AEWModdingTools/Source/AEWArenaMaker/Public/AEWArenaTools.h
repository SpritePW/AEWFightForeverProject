#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "AEWArenaTools.generated.h"

class ULevelStreaming;
class UBlueprint;
class UTexture;
class UWorld;

struct FAEWArenaListEntry
{
	FString Id;
	FString LevelName;
	bool bSelectable = false;
};

struct FAEWArenaDeletePlan
{
	int32 ArenaId = -1;
	FString Map;
	FString DisplayName;
	FString Folder;
	bool bWholeFolder = false;
	TArray<FString> Packages;
	TArray<FString> RingArenas;
	TArray<FString> UsedBy;
};

enum class EAEWRingItemKind : uint8
{
	Apron,
	Mat,
	TurnbuckleCover
};

struct FAEWRingItem
{
	FString Name;
	FString Material;
	FString Model;
	FString Picture;
	bool bInProject = false;
};

UCLASS()
class AEWARENAMAKER_API UAEWArenaTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static FString CreateArenaFromTemplate(const FString& TemplateMap, const FString& DestFolder, const FString& InName,
		bool bCreateLabel = true, int32 ChunkId = 0, bool bAddToMapsToCook = true, bool bOpenAfter = true,
		bool bRegisterArena = true, const FString& DisplayName = TEXT(""), int32 ArenaId = -1);

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 RegisterArena(const FString& LevelName, const FString& CopyFromLevelName, const FString& DisplayName,
		const FString& LabelFolder, int32 ChunkId = 0, int32 ArenaId = -1);

	static bool ReadArena(const FString& Level, int32& OutArenaId, FString& OutDisplayName);

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static bool SetArenaDisplayName(const FString& Level, const FString& DisplayName);

	static bool ReadArenaPictures(const FString& Level, FString& OutThumbnail, FString& OutBackground);

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static bool SetArenaPictures(const FString& Level, const FString& Thumbnail, const FString& Background);

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static FString MakeArenaMapName(int32 ArenaId, const FString& Name);

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static TArray<FString> GetArenaLevelNames();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 GetNextArenaId();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static bool IsArenaIdFree(int32 ArenaId);

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static bool AllowCooking(const FString& PackageName);

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static TArray<FString> FindTemplates(const FString& RootPath = TEXT(""));

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static bool RepointStreamingLevel(ULevelStreaming* StreamingLevel, const FString& NewPackageName);

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 SyncArenaList(bool bRenumber = true, bool bAsk = true);

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static bool UnregisterArena(int32 ArenaId, bool bRenumber = true);

	static bool PlanDeleteArena(const FString& Level, FAEWArenaDeletePlan& OutPlan);
	static bool DeleteArena(const FAEWArenaDeletePlan& Plan);

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 AddStartMarkers();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static bool AddCameraOverride();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static bool AddMatchRuleOverrideNodes();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static bool AddEntranceOverride();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static bool AddEntranceLights();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 AddWeaponPointMarkers();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static bool UpdateEntranceSwaps(bool bReport = true);

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static bool PreviewGameplayCamera();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static void ClearCameraPreview();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static void ToggleCameraPreview();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static TArray<FName> CameraPreviewRows();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static void SetCameraPreviewRow(FName Row);

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 MakeSharedSublevelsOwn();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 SplitBarricadeSets();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 MakeBarricadeFromSelected();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 AddBarricadeSettingsToSelected();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 RestoreMeshesFromBarricades();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 FillAudienceFromSelected();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 ClearGeneratedAudience();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 MakeSeatedCrowd();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 ConvertExistingArenas();

	static bool IsConvertingArenas();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 RemoveOverrides();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 MakeThreeSidedRing();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 MakeSixSidedRing();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 MakeEightSidedRing();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 RemoveRingType();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static bool ApplyRingTypeLook();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 MakeDoubleRing();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 RemoveDoubleRing();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 MakeRingBlueprint();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 RingTypes();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static int32 CreateRingSet();

	UFUNCTION(BlueprintCallable, Category = "AEW|Packaging")
	static int32 LabelFolder(const FString& Folder, const FString& LabelName);

	static FString RingPresetFolder();
	static TArray<UObject*> RingPresetsOf(const FString& Level);

	static AActor* CurrentRingLook();
	static TArray<int32> RingShapes();
	static int32 CurrentRingShape();
	static void SetRingShape(int32 Sides);
	static TArray<FAEWRingItem> RingItems(EAEWRingItemKind Kind);
	static UTexture* RingItemPicture(const FAEWRingItem& Item);
	static FString CurrentRingItem(EAEWRingItemKind Kind, int32 PadRow, int32 Spot);
	static bool SetRingItem(EAEWRingItemKind Kind, int32 PadRow, int32 Spot, const FAEWRingItem& Item);
	static bool RingSpotHasOwnItem(EAEWRingItemKind Kind, int32 Spot);
	static void ClearRingSpot(EAEWRingItemKind Kind, int32 Spot);
	static void MarkRingSpot(EAEWRingItemKind Kind, int32 PadRow, int32 Spot);
	static TArray<FString> GameArenas();
	static TArray<FString> OtherGameArenas();
	static bool ArenaUsesTheseRings(const FString& Arena);
	static void UseRingsInArenas(const TArray<FString>& Arenas, bool bUse);
	static void OpenRingBlueprint();
	static void OpenRingLook();
	static bool ArenaHasRing();
	static int32 MakeArenaRings(bool bRebuild, bool bDefaultLook = false, const TMap<FName, UClass*>* NewParts = nullptr);
	static bool ReadRingParts(UWorld* World, TMap<FName, UClass*>& OutParts);
	static TArray<FString> RingTemplates();

	UFUNCTION(BlueprintCallable, Category = "AEW|Arena")
	static bool UseTemplateRing(const FString& TemplateMap);

	static bool IsArenaNoRing();
	static void SetArenaNoRing(bool bNoRing);
	static bool IsOctagonPreviewed();
	static void SetOctagonPreview(bool bPreview);

	static void RegisterRingTypeLookHooks();
	static void UnregisterRingTypeLookHooks();

	static UBlueprint* EnsureStartMarkerBlueprint(const FString& ArenaFolder, bool bRebuild = false);
	static UBlueprint* EnsureCameraOverrideBlueprint(const FString& ArenaFolder, bool bRebuild, class UDataTable* Table);
	static UBlueprint* EnsureEntranceOverrideBlueprint(const FString& ArenaFolder, bool bRebuild = false);
	static UBlueprint* EnsureEntranceLightsBlueprint(const FString& ArenaFolder, bool bRebuild = false);
	static UBlueprint* EnsureWeaponMarkerBlueprint(const FString& ArenaFolder, bool bRebuild = false);

	static UBlueprint* EnsureBarricadeGuardBlueprint(const FString& ArenaFolder, UClass* PieceClass, bool bRebuild = false);

	static void HandleRemovedLevels(const TSet<FName>& Levels);
	static bool IsBusy();

	static void OpenDialog();
	static void GetArenaList(TArray<FAEWArenaListEntry>& Out);
	static void OpenSettings();
};
