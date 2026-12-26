#pragma once

#include "CoreMinimal.h"
#include "Engine/AssetUserData.h"
#include "AEWOriginals.generated.h"

class UMaterialInterface;

// On the stand-in of a material that an old mod brought along and that only exists cooked: the mod's own file.
// When the mod is packaged, the file takes the place of the stand-in.
UCLASS(meta = (DisplayName = "Original from an old mod"))
class AEWMODDINGCORE_API UAEWOriginalMaterial : public UAssetUserData
{
	GENERATED_BODY()

public:
	// Where the material was in the old mod.
	UPROPERTY(VisibleAnywhere, Category = "Old mod")
	FString OriginalPath;

	UPROPERTY()
	TArray<uint8> Data;

	virtual bool IsEditorOnly() const override { return true; }
};

namespace AEWOriginals
{
	// retoc.exe that comes with the plugin, empty when it is missing.
	AEWMODDINGCORE_API FString BundledRetoc();

	// Puts a material of a mod that retoc unpacked into its stand-in, which has to have the same name; its folder can be another one.
	// ChunkFolder: retoc's "chunks" folder. Chunk: the material's file in there.
	AEWMODDINGCORE_API bool Store(UMaterialInterface* StandIn, const FString& OriginalPath, const FString& ChunkFolder, const FString& Chunk, TArray<FString>& Log);

	// Replaces the stand-ins in a finished container (.utoc) by the originals.
	AEWMODDINGCORE_API bool AddTo(const FString& TocFile, TArray<FString>& Log);
}
