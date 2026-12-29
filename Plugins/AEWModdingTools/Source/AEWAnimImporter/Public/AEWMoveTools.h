#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "AEWMoveTools.generated.h"

class UDataTable;
class UObject;

UCLASS()
class AEWANIMIMPORTER_API UAEWMoveTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:

	UFUNCTION(BlueprintCallable, Category = "AEW|Moves")
	static TArray<FString> ImportAnimations(const TArray<FString>& Files, const FString& SetName, float PlayRate = 1.f, bool bLoop = false, bool bRootMotion = true, bool bUpdateExisting = false);

	UFUNCTION(BlueprintCallable, Category = "AEW|Moves")
	static TArray<FString> ImportMove(const TArray<FString>& Files, const FString& SetName, const FString& MoveName, int32 CopyOfMove, float PlayRate = 1.f, int32 HitFrame = -1, bool bUpdateExisting = false, int32 ReversalHitFrame = -1);

	UFUNCTION(BlueprintCallable, Category = "AEW|Moves")
	static bool SetTableRow(UDataTable* Table, FName RowName, const TMap<FString, FString>& Values, const TMap<FString, UObject*>& Objects, UDataTable* CopyFrom, FName CopyOf, const FString& OwnerLabel);

	UFUNCTION(BlueprintCallable, Category = "AEW|Moves")
	static void RefreshTable(UDataTable* Table);

	UFUNCTION(BlueprintCallable, Category = "AEW|Moves")
	static bool RenameTableRow(UDataTable* Table, FName OldName, FName NewName);
};
