#pragma once

#include "CoreMinimal.h"

class UDataTable;

struct AEWMODDINGCORE_API FAEWDeletePlan
{
	FString What;
	TArray<FString> Packages;
	FString Folder;
	FString KeptLabel;
	TArray<TPair<UDataTable*, FName>> Rows;
	TArray<UDataTable*> Composites;
	TArray<FString> UsedBy;
	TArray<FString> Notes;

	void AddRow(UDataTable* Table, FName Row);
};

namespace AEWDelete
{
	AEWMODDINGCORE_API void AssetsIn(const FString& Folder, TArray<FString>& Packages);

	AEWMODDINGCORE_API TArray<FString> UsersOf(const TArray<FString>& Packages, const TArray<UDataTable*>& IgnoreTables = TArray<UDataTable*>(), bool bIgnoreAllTables = false);

	AEWMODDINGCORE_API bool IsEssential(const FAEWDeletePlan& Plan);
	AEWMODDINGCORE_API bool IsEssential(const TArray<FString>& Packages);

	AEWMODDINGCORE_API FString ListOf(const TArray<FString>& Lines, int32 Most = 10);

	AEWMODDINGCORE_API bool Ask(const FAEWDeletePlan& Plan);
	AEWMODDINGCORE_API bool Ask(const FString& Question);

	AEWMODDINGCORE_API int32 DeletePackages(const TArray<FString>& Packages, TArray<FString>& OutLeft);

	AEWMODDINGCORE_API bool Run(const FAEWDeletePlan& Plan, TArray<FString>& Log);
}
