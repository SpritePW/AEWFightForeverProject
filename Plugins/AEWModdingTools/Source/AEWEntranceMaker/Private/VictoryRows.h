#pragma once

#include "CoreMinimal.h"

class UDataTable;
struct FEntranceRequest;

struct FVictoryAssets
{
	FString Sequence;
	FString Winner;
	FString Partner;
};

namespace VictoryRows
{
	FName KeyOf(int32 Id);

	bool IdOf(FName Key, int32& OutId);

	TArray<int32> Ids(const UDataTable* Table);

	TArray<FName> RowsOf(const UDataTable* Table, int32 Id);

	TArray<FString> TypesFor(const FEntranceRequest& Request);

	bool Read(const UDataTable* Table, int32 Id, FEntranceRequest& OutRequest, FVictoryAssets& OutAssets);

	bool Write(UDataTable* Table, const FEntranceRequest& Request, const FVictoryAssets& Assets, TArray<FName>& OutRows, TArray<FString>& OutLog);
}
