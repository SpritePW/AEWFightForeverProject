#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UPackage;
class USkeletalMesh;
class UTexture2D;
struct FEditPartMakerTables;
struct FPartRequest;

namespace OldModImporter
{
	struct FResult
	{
		FString Name;
		FString Folder;
		FString OldMesh;
		FString OldThumbnail;
		bool bReplacesBody = false;
		TWeakObjectPtr<USkeletalMesh> Mesh;
		TWeakObjectPtr<UTexture2D> Thumbnail;
		TArray<UPackage*> Packages;
	};

	void MakeSharedMaterials(TArray<FString>& Log);

	bool Import(const FString& TocFile, FResult& Out, TArray<FString>& Log);

	void FillRequest(const FEditPartMakerTables& Tables, const FResult& Result, FPartRequest& Request, TArray<FString>& Log);

	void Unload(const FResult& Result);
}
