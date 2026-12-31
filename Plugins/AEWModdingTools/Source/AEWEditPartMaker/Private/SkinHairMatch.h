#pragma once

#include "CoreMinimal.h"

class UPackage;
class USkeletalMesh;

namespace SkinHairMatch
{
	bool Match(USkeletalMesh* Mesh, TArray<UPackage*>& Packages, TArray<FString>& Log);
}
