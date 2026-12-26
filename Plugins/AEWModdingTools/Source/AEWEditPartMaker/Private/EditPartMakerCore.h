#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UDataTable;
class USkeletalMesh;

DECLARE_LOG_CATEGORY_EXTERN(LogAEWEditPartMaker, Log, All);

struct FPartRequest
{
	TWeakObjectPtr<USkeletalMesh> Mesh;
	FString RowName;
	FString Label;
	FString Slot;
	FString Gender;
	FString FaceType;
	FString Attire;
	FString WACategory;
	FString CompatibleCategory = TEXT("---");
	FString ThumbnailPath;
	FString WAName;
	int32 PartsID = 0;
	int32 UnlockID = 0;
	int32 ChunkID = 0;		// 0 = automatic
	bool bOverwrite = false;

	bool SameAs(const FPartRequest& Other) const;
};

struct FEditPartMakerTables
{
	UDataTable* Parts = nullptr;
	UDataTable* PartsList = nullptr;
	UDataTable* Unlock = nullptr;
	UDataTable* BaseUnlock = nullptr;
	UDataTable* Category = nullptr;

	bool IsUsable() const { return Parts && Unlock; }
};

struct FPartDeletePlan
{
	TArray<FName> Rows;
	TArray<FName> UnlockRows;
	TArray<FString> Folders;		// imported mods, deleted with everything in them
	TArray<FString> Packages;		// all assets that go
	TArray<FString> Kept;			// folders of hand-made parts: only the parts asset and its label go
	TArray<FString> Protected;		// rows that can't be deleted
};

namespace EditPartMaker
{
	FEditPartMakerTables LoadTables(TArray<FString>& OutErrors);

	TArray<FString> GetEnumOptions(const UDataTable* PartsTable, const TCHAR* FieldName);
	TArray<FString> GetCategoryOptions(const UDataTable* CategoryTable);

	void SuggestIds(const FEditPartMakerTables& Tables, const FString& IgnoreRow, int32& OutPartsID, int32& OutUnlockID);

	void FillDefaultsFromMesh(USkeletalMesh* Mesh, FPartRequest& Request);

	void Validate(const FEditPartMakerTables& Tables, const FPartRequest& Request, TArray<FString>& OutErrors, TArray<FString>& OutWarnings);

	bool MakePart(const FEditPartMakerTables& Tables, const FPartRequest& Request, TArray<FString>& OutLog);

	// Package of the part's WA_ asset, empty when the row has none.
	FString GetPartPackage(const FEditPartMakerTables& Tables, FName Row);

	// The label the part is or will be packaged with, empty when not known yet.
	FString LabelFor(const FEditPartMakerTables& Tables, const FPartRequest& Request);

	// Fills the request with what the row and its WA_ asset have, to edit the part. False when there is no such row.
	bool ReadPart(const FEditPartMakerTables& Tables, FName Row, FPartRequest& OutRequest, TArray<FString>& OutLog);

	void PlanDelete(const FEditPartMakerTables& Tables, const TArray<FName>& Rows, FPartDeletePlan& OutPlan);

	bool DeleteParts(const FEditPartMakerTables& Tables, const FPartDeletePlan& Plan, TArray<FString>& OutLog);
}
