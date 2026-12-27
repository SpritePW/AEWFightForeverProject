#pragma once

#include "CoreMinimal.h"

class UObject;
class UDataTable;
class UPackage;
class UPrimaryAssetLabel;
class UAEWModdingSettings;

namespace AEWPackaging
{
	AEWMODDINGCORE_API const UAEWModdingSettings* Settings();

	AEWMODDINGCORE_API int32 EssentialsChunk();

	AEWMODDINGCORE_API FString EssentialsPak();

	AEWMODDINGCORE_API bool IsEssentialLabel(const FString& LabelPackage);

	AEWMODDINGCORE_API void AddToEssentials(const FString& LabelPackage, const TArray<UObject*>& Assets, TArray<UPackage*>& ToSave, TArray<FString>* Log = nullptr);

	AEWMODDINGCORE_API void ApplyEssentialLabels(TArray<UPackage*>& ToSave, TArray<FString>* Log = nullptr);

	AEWMODDINGCORE_API bool MergeOldTableLabels(TArray<FString>* Log = nullptr);

	AEWMODDINGCORE_API int32 ChooseLabelsToCook();

	AEWMODDINGCORE_API void OpenChunkNames();

	AEWMODDINGCORE_API FString CleanModName(const FString& In);

	AEWMODDINGCORE_API FString UatLogPath();

	AEWMODDINGCORE_API bool UatLogShowsSuccess(const FString& Path);

	AEWMODDINGCORE_API int32 ProcessLastPackage(TArray<FString>& Log);

	AEWMODDINGCORE_API bool PackageProject();

	AEWMODDINGCORE_API bool ChoosePackageFolder(FString& OutFolder);

	AEWMODDINGCORE_API bool LaunchPackage(const FString& Folder, bool bAllowBuild);

	AEWMODDINGCORE_API bool FindLastPackagePaks(FString& OutPaksDir, FString& OutArchiveDir, bool& bOutMove, TArray<FString>& Log);

	AEWMODDINGCORE_API int32 ProcessStandaloneChunks(const FString& PaksFolder, const FString& OutDir, const FString& ZipName, const TArray<int32>& ModChunks, const FString& TablesPak, const FDateTime& NotBefore, TArray<FString>& Log, bool bMove);

	AEWMODDINGCORE_API int32 ProcessPackagedChunks(const FString& PaksFolder, const FString& PackageFolder, TArray<FString>& Log, bool bMove);

	AEWMODDINGCORE_API FString OutputFolderFor(const FString& PackageFolder);

	constexpr int32 FirstModChunk = 12;

	AEWMODDINGCORE_API bool IsReservedChunk(int32 ChunkId);

	AEWMODDINGCORE_API int32 NextFreeChunkId();

	AEWMODDINGCORE_API int32 ChunkForLabel(const FString& LabelPackage);

	AEWMODDINGCORE_API int32 ResolveChunk(const FString& LabelPackage, int32 Wanted, TArray<FString>* Log = nullptr);

	AEWMODDINGCORE_API void GetModsByChunk(TMap<int32, TArray<FString>>& Out, const FString& ExceptLabel = FString());

	AEWMODDINGCORE_API FText DescribeChunk(const FString& LabelPackage, int32 Wanted);

	AEWMODDINGCORE_API UPrimaryAssetLabel* FindLabelAsset(const FString& LabelPackage);

	AEWMODDINGCORE_API bool SetLabelChunk(UPrimaryAssetLabel* Label, int32 ChunkId, TArray<FString>* Log = nullptr);

	AEWMODDINGCORE_API void SetLabelCooked(UPrimaryAssetLabel* Label, bool bCook);

	AEWMODDINGCORE_API bool MatchCookPriority(UPrimaryAssetLabel* Label);

	AEWMODDINGCORE_API FSimpleMulticastDelegate& OnChunksChanged();

	AEWMODDINGCORE_API UPrimaryAssetLabel* UpdateLabel(const FString& LabelPackage, int32 ChunkId, const TArray<UObject*>& Assets,
		bool bLabelDirectory, bool bRecursive, TArray<UPackage*>& ToSave, TArray<FString>* Log = nullptr);

	AEWMODDINGCORE_API UPrimaryAssetLabel* LabelSharedTables(const TArray<UObject*>& Objects, TArray<UPackage*>& ToSave, TArray<FString>* Log = nullptr);

	enum class ETableLabels : uint8
	{
		Changed,
		ModRows,
		All
	};

	AEWMODDINGCORE_API void GetExtendedTables(TArray<UDataTable*>& Out, TArray<FString>* Log = nullptr);

	AEWMODDINGCORE_API int32 RebuildTableLabels(TArray<FString>& Log, ETableLabels Mode = ETableLabels::Changed, const TArray<UDataTable*>* OnlyTables = nullptr);

	AEWMODDINGCORE_API int32 CookOnlyLabelledContent(TArray<FString>& Log, int32* OutMissing = nullptr);

	AEWMODDINGCORE_API int32 ClearUnlabelledChunks(bool bAsk, TArray<FString>& Log);

	AEWMODDINGCORE_API int32 CollectLabelledPackages(TArray<FString>& OutPackages);

	AEWMODDINGCORE_API bool AllowCooking(const FString& PackageName, TArray<FString>* Log = nullptr);

	AEWMODDINGCORE_API void AllowCookingOf(const TArray<UObject*>& Objects, TArray<FString>* Log = nullptr);
}
