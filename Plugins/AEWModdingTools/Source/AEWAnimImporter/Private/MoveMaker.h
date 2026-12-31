#pragma once

#include "CoreMinimal.h"

class UAnimMontage;
class UAnimSequence;
class UAnimSequenceBase;
class UPackage;
struct FAnimNotifyEvent;
struct FAEWDeletePlan;

namespace EMoveRole
{
	enum Type
	{
		Attacker,
		Opponent,
		Partner,
		ReversalAttacker,
		ReversalOpponent,
		ReversalPartner,
		ConnectAttacker,
		ConnectOpponent,
		Count,
		None = Count
	};
}

namespace EMoveEnding
{
	enum Type
	{
		Any,
		FaceUp,
		FaceDown,
		Standing,
		Other,
		Count
	};
}

struct FMoveType
{
	int32 Category = 0;
	FString Name;
};

struct FMoveTemplate
{
	int32 Index = 0;
	int32 Category = 0;
	EMoveEnding::Type Ending = EMoveEnding::Any;
	float Length = 0.f;
	FString Name;
	FString Table;
	FString Montages[EMoveRole::Count];
	bool bReach = false;
	bool bStartsAtOnce = false;

	int32 Parts() const { return !Montages[EMoveRole::Partner].IsEmpty() ? 3 : !Montages[EMoveRole::Opponent].IsEmpty() ? 2 : 1; }
	int32 ReversalParts() const { return Montages[EMoveRole::ReversalOpponent].IsEmpty() ? 0 : Parts() == 3 ? 3 : 2; }
	bool HasConnect() const { return !Montages[EMoveRole::ConnectOpponent].IsEmpty(); }
	FString Label() const;
};

struct FMoveRequest
{
	int32 Template = 0;
	int32 Id = 0;
	int32 UnlockId = 0;
	FString Name;
	FString Label;
	UAnimMontage* Montages[EMoveRole::Count] = {};
};

struct FMadeMove
{
	int32 Id = 0;
	int32 UnlockId = 0;
	int32 Category = 0;
	FString Name;
	UAnimMontage* Montages[EMoveRole::Count] = {};
};

struct FMoveSound
{
	int32 Role = 0;
	int32 Frame = 0;
	FString Sound;

	bool operator==(const FMoveSound& Other) const { return Role == Other.Role && Frame == Other.Frame && Sound == Other.Sound; }
};

struct FMadeEntry
{
	int32 Id = 0;
	FString Name;
	FString Type;
	FString Set;
	FString Montage;
};

namespace MoveMaker
{
	TArray<FMadeEntry> AllMade();

	float Moved(float Time, float OldImpact, float NewImpact, float OldLength, float NewLength);

	bool FindMade(UAnimMontage* Montage, FMadeMove& Out);

	bool Rename(int32 Id, const FString& Name, TArray<UPackage*>& Packages, TArray<FString>& Log);

	const TArray<TSharedPtr<FMoveTemplate>>& Templates();

	const TArray<TSharedPtr<FMoveType>>& Types();

	TSharedPtr<FMoveTemplate> FindTemplate(int32 Index);

	TSharedPtr<FMoveTemplate> TypicalTemplate(int32 Category, EMoveEnding::Type Ending);

	bool Fits(const FMoveTemplate& Template, int32 Category, EMoveEnding::Type Ending);

	const TCHAR* RoleName(int32 Role);

	const TCHAR* RoleTitle(int32 Role);

	const TCHAR* EndingName(int32 Ending);

	float ImpactTime(const FMoveTemplate& Template, bool bReversal);

	int32 GiveSounds(UAnimSequence* Target, const FString& SourceMontage, float SourceImpact, float TargetImpact, TArray<FString>& Log);

	TArray<FMoveSound> SoundsFor(const FString& SourceMontage, int32 Role, float SourceImpact, float TargetImpact, float TargetLength, float FileFps);

	FString SoundIn(const FAnimNotifyEvent& Event);

	FString SoundName(const FString& Sound);

	bool AddSound(UAnimSequence* Sequence, const FString& Sound, float Time, TArray<FString>& Log);

	int32 GiveNotifies(UAnimMontage* Target, const FString& SourceName, float SourceImpact, float TargetImpact, TArray<FString>& Log);

	TSet<FString> MontagesOfOthers(int32 Id);

	void PlanRows(int32 Id, const FString& SetFolder, FAEWDeletePlan& Plan);

	void SuggestIds(int32& OutMoveId, int32& OutUnlockId);

	bool AddRows(const FMoveRequest& Request, TArray<UPackage*>& Packages, TArray<FString>& Log);
}
