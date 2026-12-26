#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UPackage;
class USkeletalMesh;
class UTexture2D;
struct FEditPartMakerTables;
struct FPartRequest;

// Rebuilds the model, materials, textures, physics and cloth of a packed mod (.utoc + .ucas) as normal assets of this project.
namespace OldModImporter
{
	struct FResult
	{
		FString Name;					// "AZM" for z_AZM_3015_P
		FString Folder;					// where its assets are
		FString OldMesh;				// the game mesh the mod replaced
		FString OldThumbnail;			// name of the thumbnail it replaced
		bool bReplacesBody = false;		// a whole wrestler: the mod also hid the game's body
		TWeakObjectPtr<USkeletalMesh> Mesh;
		TWeakObjectPtr<UTexture2D> Thumbnail;
		TArray<UPackage*> Packages;
	};

	// Makes MM_Hair_2, the hair material all old wrestler mods share, and the label that puts it in Essentials_P.
	// Does nothing when they are there.
	void MakeSharedMaterials(TArray<FString>& Log);

	bool Import(const FString& TocFile, FResult& Out, TArray<FString>& Log);

	// Slot, gender, category, names and IDs for the part, from what the mod replaced.
	void FillRequest(const FEditPartMakerTables& Tables, const FResult& Result, FPartRequest& Request, TArray<FString>& Log);

	// Frees the memory of an imported mod after it was saved.
	void Unload(const FResult& Result);
}
