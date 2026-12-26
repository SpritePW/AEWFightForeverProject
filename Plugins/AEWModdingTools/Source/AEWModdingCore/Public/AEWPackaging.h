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

	// Labels the assets for Essentials_P and adds the label to Essential Mods. Others in their folder are left out.
	AEWMODDINGCORE_API void AddToEssentials(const FString& LabelPackage, const TArray<UObject*>& Assets, TArray<UPackage*>& ToSave, TArray<FString>* Log = nullptr);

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

	// 1 to 11 are the game's and Essentials'. Every other chunk can be used, also by several mods together.
	constexpr int32 FirstModChunk = 12;

	AEWMODDINGCORE_API bool IsReservedChunk(int32 ChunkId);

	AEWMODDINGCORE_API int32 NextFreeChunkId();

	// The chunk the label has, else the next free one.
	AEWMODDINGCORE_API int32 ChunkForLabel(const FString& LabelPackage);

	// The chunk to use for a label: Wanted when it isn't 0 (automatic) or reserved.
	AEWMODDINGCORE_API int32 ResolveChunk(const FString& LabelPackage, int32 Wanted, TArray<FString>* Log = nullptr);

	// Which mods are in which chunk, without the reserved ones and without the mod of ExceptLabel.
	AEWMODDINGCORE_API void GetModsByChunk(TMap<int32, TArray<FString>>& Out, const FString& ExceptLabel = FString());

	// For the user: where the label goes and what is packed with it.
	AEWMODDINGCORE_API FText DescribeChunk(const FString& LabelPackage, int32 Wanted);

	// The label when it is made already.
	AEWMODDINGCORE_API UPrimaryAssetLabel* FindLabelAsset(const FString& LabelPackage);

	// Moves a label to another chunk and saves it. The pak name goes along when nothing else is in the old chunk.
	AEWMODDINGCORE_API bool SetLabelChunk(UPrimaryAssetLabel* Label, int32 ChunkId, TArray<FString>* Log = nullptr);

	AEWMODDINGCORE_API FSimpleMulticastDelegate& OnChunksChanged();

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
