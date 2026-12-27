#pragma once

#include "CoreMinimal.h"

namespace AEWStandalone
{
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

	AEWMODDINGCORE_API void GetUnits(TArray<FUnit>& Out, TArray<FString>* OutUnowned = nullptr);

	AEWMODDINGCORE_API bool Start(const TArray<FUnit>& Units, const FString& PackageFolder, TArray<FString>& Log, bool bEssentialsOnly = false);

	AEWMODDINGCORE_API bool PackageAll();

	AEWMODDINGCORE_API bool PackageEssentials();

	AEWMODDINGCORE_API bool IsRunning();

	AEWMODDINGCORE_API void Stop();

	AEWMODDINGCORE_API FText Status();

	AEWMODDINGCORE_API FDateTime HandledUatStamp();

	AEWMODDINGCORE_API int32 RecoverInterruptedRun(TArray<FString>& Log);

	AEWMODDINGCORE_API void Shutdown();
}
