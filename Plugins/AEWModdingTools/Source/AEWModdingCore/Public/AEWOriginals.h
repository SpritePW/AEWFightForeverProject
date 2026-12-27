#pragma once

#include "CoreMinimal.h"
#include "Engine/AssetUserData.h"
#include "AEWOriginals.generated.h"

class UMaterialInterface;

UCLASS(meta = (DisplayName = "Original from an old mod"))
class AEWMODDINGCORE_API UAEWOriginalMaterial : public UAssetUserData
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, Category = "Old mod")
	FString OriginalPath;

	UPROPERTY()
	TArray<uint8> Data;

	virtual bool IsEditorOnly() const override { return true; }
};

namespace AEWOriginals
{
	AEWMODDINGCORE_API FString BundledRetoc();

	AEWMODDINGCORE_API bool Store(UMaterialInterface* StandIn, const FString& OriginalPath, const FString& ChunkFolder, const FString& Chunk, TArray<FString>& Log);

	AEWMODDINGCORE_API bool AddTo(const FString& TocFile, TArray<FString>& Log);
}
