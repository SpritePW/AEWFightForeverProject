#pragma once

#include "CoreMinimal.h"

class UPackage;
class USkeletalMesh;

namespace ModelCloth
{
	FString FileFor(const FString& FbxFile);

	bool Attach(USkeletalMesh* Mesh, const FString& File, TArray<UPackage*>& ToSave, TArray<FString>& Log);

	void Startup();

	void Shutdown();
}
