#pragma once

#include "CoreMinimal.h"

// Standalone mod packaging (Option A), the default for Package Project.
// Mods without rows of their own are cooked together in one pass, with no tables.
// The tables and the mods in Settings > Essential Mods are packaged apart, as Essentials_P (PackageEssentials).
// Every mod with rows gets its own pass: the _New tables are trimmed to its rows plus the shared rows,
// and its zip gets DataTables_P (only the tables and enums it changes) + its own chunks.
// The AEW Table Merger puts those rows into Essentials_P. DataTables_P itself doesn't go into ~mods.
namespace AEWStandalone
{
	// One shipped mod = every label whose chunk ends up in the same zip.
	struct FUnit
	{
		FString Zip;
		TArray<int32> Chunks;
		TArray<FString> Labels;
		TArray<FString> Mods;
		TMap<FString, TSet<FName>> Rows;
		int32 Owned = 0;
		int32 Shared = 0;
	};

	// Only labels ticked for cooking count, and not the Essential Mods. OutUnowned gets "Table: Row" for rows no cooked mod owns
	// whose owner isn't an unticked mod; they go into no pack.
	AEWMODDINGCORE_API void GetUnits(TArray<FUnit>& Out, TArray<FString>* OutUnowned = nullptr);

	// bEssentialsOnly: just one cook of Essentials_P (Units is ignored).
	AEWMODDINGCORE_API bool Start(const TArray<FUnit>& Units, const FString& PackageFolder, TArray<FString>& Log, bool bEssentialsOnly = false);

	// What Package Project runs: warns about unowned rows, asks for the folder, then starts.
	AEWMODDINGCORE_API bool PackageAll();

	// Not part of a normal run: packages Essentials_P = every extended table (composite, _Original, _New), the _New tables with only
	// the rows of the Essential Mods (and shared rows), and those mods' assets. Asks for the folder, then starts.
	AEWMODDINGCORE_API bool PackageEssentials();

	AEWMODDINGCORE_API bool IsRunning();

	// Restores the tables and labels once the current step can be stopped.
	AEWMODDINGCORE_API void Stop();

	AEWMODDINGCORE_API FText Status();

	// UAT logs at or before this time were handled here and must not be processed as a normal package.
	AEWMODDINGCORE_API FDateTime HandledUatStamp();

	// Puts the original table files back after a run the editor never finished (crash or close).
	// Returns the number of files restored, or -1 if some packages were already loaded.
	AEWMODDINGCORE_API int32 RecoverInterruptedRun(TArray<FString>& Log);

	AEWMODDINGCORE_API void Shutdown();
}
