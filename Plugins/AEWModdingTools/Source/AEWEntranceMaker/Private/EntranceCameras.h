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
};

struct FEntranceCameras
{
	bool bKnown = false;
	float FadeIn = 0.5f;
	float FadeOut = 0.5f;
	TArray<FEntranceShot> Shots;
};

class FEntrancePath
{
public:
	bool Load(const UAnimSequence* Anim);
	FVector At(float Time, const FVector& Location, float Yaw) const;

private:
	TArray<FVector> Points;
};

namespace EntranceCameras
{
	TArray<FEntranceShot> DefaultShots(float Seconds);

	int32 ShotAt(const TArray<FEntranceShot>& Shots, float Time);

	float StartOf(const TArray<FEntranceShot>& Shots, int32 Index);

	float EndOf(const TArray<FEntranceShot>& Shots, int32 Index, float Seconds);

	FEntranceView ViewAt(const FEntranceShot& Shot, float Start, float End, float Time);

	void Place(const FEntranceShot& Shot, float Start, float End, float Time, const FEntrancePath& Path, const FVector& Location, float Yaw, FVector& OutAt, FRotator& OutLook);

	void SetFromView(FEntranceView& View, bool bFollow, float Start, float Time, const FEntrancePath& Path, const FVector& Location, float Yaw, const FVector& At, const FRotator& Look);

	float FieldOfView(float Lens);

	ULevelSequence* Build(const FString& Folder, const FString& Name, const UAnimSequence* Anim, const FVector& Location, float Yaw, const FEntranceCameras& Cameras, TArray<FString>& OutLog);

	bool Read(const ULevelSequence* Sequence, FEntranceCameras& Out);

	bool Update(ULevelSequence* Sequence, const UAnimSequence* Anim, const FVector& Location, float Yaw, const FEntranceCameras& Cameras, TArray<FString>& OutLog);
}
