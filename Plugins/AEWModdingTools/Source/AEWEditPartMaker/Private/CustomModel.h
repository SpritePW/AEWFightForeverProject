#pragma once

#include "CoreMinimal.h"

class UPackage;
class USkeletalMesh;

namespace CustomModel
{
	void MakeShared(TArray<FString>& Log);

	bool UsesSharedSkeleton(const USkeletalMesh* Mesh);

	bool Prepare(USkeletalMesh* Mesh, TArray<UPackage*>& ToSave, TArray<FString>& Log);
}
