#pragma once

#include "CoreMinimal.h"
#include "UObject/WeakObjectPtr.h"

class UAnimSequence;
class USkeletalMesh;
class USkeletalMeshComponent;
class USkeleton;

namespace AEWSeatedCrowd
{
	struct FClips
	{
		TArray<TWeakObjectPtr<UAnimSequence>> Chairs;
		TArray<TWeakObjectPtr<UAnimSequence>> Stands;
		TWeakObjectPtr<USkeleton> Skeleton;

		int32 Num() const
		{
			return Chairs.Num() + Stands.Num();
		}
	};

	bool Get(FClips& Out, TArray<FString>& Log);

	bool CanSit(const USkeletalMesh* Mesh, const FClips& Clips);

	void Pose(USkeletalMeshComponent* Component, UAnimSequence* Clip, float Share);

	void Play(USkeletalMeshComponent* Component, UAnimSequence* Clip, float Share, float Rate);
}
