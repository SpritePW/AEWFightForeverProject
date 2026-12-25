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

	// The chunk of Essentials_P: the data tables label and the Essential Mods.
	AEWMODDINGCORE_API int32 EssentialsChunk();

	// "Essentials_P"
	AEWMODDINGCORE_API FString EssentialsPak();

	AEWMODDINGCORE_API bool IsEssentialLabel(const FString& LabelPackage);

	// Gives the labels in Essential Mods the Essentials chunk.
	AEWMODDINGCORE_API void ApplyEssentialLabels(TArray<UPackage*>& ToSave, TArray<FString>* Log = nullptr);

	// Moves the assets of the old PAL_AEWBaseTables, PAL_AEWNewTables and PAL_AEWEssentials to the data tables label and deletes them.
	// Returns false when there was nothing to move.
	AEWMODDINGCORE_API bool MergeOldTableLabels(TArray<FString>* Log = nullptr);

	AEWMODDINGCORE_API int32 ChooseLabelsToCook();

	AEWMODDINGCORE_API void OpenChunkNames();

	AEWMODDINGCORE_API FString CleanModName(const FString& In);

	AEWMODDINGCORE_API FString UatLogPath();

	AEWMODDINGCORE_API bool UatLogShowsSuccess(const FString& Path);

	AEWMODDINGCORE_API int32 ProcessLastPackage(TArray<FString>& Log);

	AEWMODDINGCORE_API bool PackageProject();

	AEWMODDINGCORE_API bool ChoosePackageFolder(FString& OutFolder);

	// Starts BuildCookRun for the folder without asking anything. bAllowBuild=false skips -build and -clean.
	AEWMODDINGCORE_API bool LaunchPackage(const FString& Folder, bool bAllowBuild);

	AEWMODDINGCORE_API bool FindLastPackagePaks(FString& OutPaksDir, FString& OutArchiveDir, bool& bOutMove, TArray<FString>& Log);

	// Moves the mod's chunks, plus the Essentials chunk under the name TablesPak (empty = leave it out), into <OutDir>/<ZipName>.zip
	// (or the <OutDir>/<ZipName> folder when Archive Automatically is off).
	// Pak files older than NotBefore are leftovers from an earlier cook and are ignored.
	AEWMODDINGCORE_API int32 ProcessStandaloneChunks(const FString& PaksFolder, const FString& OutDir, const FString& ZipName, const TArray<int32>& ModChunks, const FString& TablesPak, const FDateTime& NotBefore, TArray<FString>& Log, bool bMove);

	AEWMODDINGCORE_API int32 ProcessPackagedChunks(const FString& PaksFolder, const FString& PackageFolder, TArray<FString>& Log, bool bMove);

	AEWMODDINGCORE_API FString OutputFolderFor(const FString& PackageFolder);

	AEWMODDINGCORE_API int32 NextFreeChunkId();

	AEWMODDINGCORE_API int32 ChunkForLabel(const FString& LabelPackage);

	AEWMODDINGCORE_API UPrimaryAssetLabel* UpdateLabel(const FString& LabelPackage, int32 ChunkId, const TArray<UObject*>& Assets,
		bool bLabelDirectory, bool bRecursive, TArray<UPackage*>& ToSave, TArray<FString>* Log = nullptr);

	AEWMODDINGCORE_API UPrimaryAssetLabel* LabelSharedTables(const TArray<UObject*>& Objects, TArray<UPackage*>& ToSave, TArray<FString>* Log = nullptr);

	enum class ETableLabels : uint8
	{
		Changed,	// composites with _New rows, their parents and the _New tables (the combined build)
		ModRows,	// only the _New tables that have rows, plus Always Label Tables (one mod on its own)
		All			// OnlyTables (composites with their parents, plain _New tables) even when empty: the default tables
	};

	// Every extended table: the composites with a _New table and the _New tables themselves. Tables whose links to sounds got
	// lost in this project are left out and named in Log.
	AEWMODDINGCORE_API void GetExtendedTables(TArray<UDataTable*>& Out, TArray<FString>* Log = nullptr);

	AEWMODDINGCORE_API int32 RebuildTableLabels(TArray<FString>& Log, ETableLabels Mode = ETableLabels::Changed, const TArray<UDataTable*>* OnlyTables = nullptr);

	AEWMODDINGCORE_API int32 CookOnlyLabelledContent(TArray<FString>& Log, int32* OutMissing = nullptr);

	AEWMODDINGCORE_API int32 ClearUnlabelledChunks(bool bAsk, TArray<FString>& Log);

	AEWMODDINGCORE_API int32 CollectLabelledPackages(TArray<FString>& OutPackages);

	AEWMODDINGCORE_API bool AllowCooking(const FString& PackageName, TArray<FString>* Log = nullptr);

	AEWMODDINGCORE_API void AllowCookingOf(const TArray<UObject*>& Objects, TArray<FString>* Log = nullptr);
}
