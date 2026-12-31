#pragma once

#include "CoreMinimal.h"

class UAnimSequence;
class ULevelSequence;

struct FEntranceView
{
	FVector Position = FVector(430.f, 40.f, 25.f);
	FVector LookAt = FVector(0.f, 0.f, 5.f);
	float Lens = 25.f;
};

struct FEntranceShot
{
	float Seconds = 8.f;
	FEntranceView From;
	FEntranceView To;
	bool bFollow = true;
	bool bMoves = false;
	bool bSoft = true;
	bool bJoined = false;
};

struct FEntranceCamera
{
	FVector At = FVector::ZeroVector;
	FRotator Look = FRotator::ZeroRotator;
	float Lens = 25.f;
};

struct FEntranceCameras
{
	bool bKnown = false;
	bool bInRing = false;
	float FadeIn = 0.5f;
	float FadeOut = 0.5f;
	TArray<FEntranceShot> Shots;
};

class FEntrancePath
{
public:
	FVector Shift = FVector::ZeroVector;

	bool Load(const TArray<UAnimSequence*>& Anims);
	FVector At(float Time, const FVector& Location, float Yaw) const;

private:
	TArray<FVector> Points;
};

namespace EntranceCameras
{
	float Length(const TArray<UAnimSequence*>& Anims);

	TArray<FEntranceShot> DefaultShots(float Seconds, int32 Wrestlers);

	int32 ShotAt(const TArray<FEntranceShot>& Shots, float Time);

	float StartOf(const TArray<FEntranceShot>& Shots, int32 Index);

	float EndOf(const TArray<FEntranceShot>& Shots, int32 Index, float Seconds);

	int32 FirstOf(const TArray<FEntranceShot>& Shots, int32 Index);

	int32 LastOf(const TArray<FEntranceShot>& Shots, int32 Index);

	bool IsMoving(const TArray<FEntranceShot>& Shots, int32 Index);

	FEntranceCamera Place(const TArray<FEntranceShot>& Shots, int32 Index, float Time, float Seconds, const FEntrancePath& Path, const FVector& Location, float Yaw);

	FEntranceView MakeView(const FEntranceCamera& Camera, bool bFollow, float Start, float Time, const FEntrancePath& Path, const FVector& Location, float Yaw);

	float FieldOfView(float Lens);

	ULevelSequence* Build(const FString& Folder, const FString& Name, const TArray<UAnimSequence*>& Anims, const FVector& Location, float Yaw, const FEntranceCameras& Cameras, TArray<FString>& OutLog);

	bool Read(const ULevelSequence* Sequence, FEntranceCameras& Out);

	bool Update(ULevelSequence* Sequence, const TArray<UAnimSequence*>& Anims, const FVector& Location, float Yaw, const FEntranceCameras& Cameras, bool bNewPath, TArray<FString>& OutLog);
}
