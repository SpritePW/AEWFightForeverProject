#include "MoveMaker.h"
#include "AnimImporterCore.h"
#include "AnimImporterSettings.h"
#include "AEWDelete.h"
#include "AEWOwnership.h"
#include "AEWTableUtils.h"

#include "Algo/Find.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Animation/AnimTypes.h"
#include "Dom/JsonObject.h"
#include "Engine/DataTable.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/EnumProperty.h"
#include "UObject/Package.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/UnrealType.h"

namespace
{
	const TCHAR* const ClipGroup = TEXT("080");
	const TCHAR* const TableRoot = TEXT("/Game/GameData/Assets/DataTable/");

	struct FAnimTableFields
	{
		const TCHAR* Table;
		const TCHAR* Montages[EMoveRole::ConnectAttacker];
	};

	const FAnimTableFields AnimTables[] = {
		{ TEXT("DT_ChainMoves"), { TEXT("AnimationA"), TEXT("AnimationB"), TEXT(""), TEXT("ReversalAnimationA"), TEXT("ReversalAnimationB"), TEXT("") } },
		{ TEXT("DT_StandAttack"), { TEXT("AttackAnimation"), TEXT(""), TEXT(""), TEXT("ReversalAnimationA"), TEXT("ReversalAnimationB"), TEXT("") } },
		{ TEXT("DT_RunningAttack"), { TEXT("AttackAnimation"), TEXT(""), TEXT(""), TEXT("ReversalAnimationA"), TEXT("ReversalAnimationB"), TEXT("") } },
		{ TEXT("DT_DownAttack"), { TEXT("AttackAnimation"), TEXT(""), TEXT(""), TEXT("ReversalAnimationA"), TEXT("ReversalAnimationB"), TEXT("") } },
		{ TEXT("DT_StandTaunt"), { TEXT("Montage"), TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT("") } },
		{ TEXT("DT_TwoPlatoons"), { TEXT("\u30D2\u30C3\u30C8\u540C\u671F.Montage_A"), TEXT("\u30D2\u30C3\u30C8\u540C\u671F.Montage_B"), TEXT("\u30D2\u30C3\u30C8\u540C\u671F.Montage_C"),
			TEXT("\u30EA\u30D0\u30FC\u30B5\u30EB\u540C\u671F.Montage_A"), TEXT("\u30EA\u30D0\u30FC\u30B5\u30EB\u540C\u671F.Montage_B"), TEXT("\u30EA\u30D0\u30FC\u30B5\u30EB\u540C\u671F.Montage_C") } },
	};

	const TCHAR* const ReversalStarts[] = { TEXT("ReversalStartPosition"), TEXT("LSReversalStartPosition") };

	struct FTypeName
	{
		int32 Category;
		const TCHAR* Name;
	};

	const FTypeName TypeNames[] = {
		{ 1, TEXT("Strike, light punch") },
		{ 2, TEXT("Strike, strong punch") },
		{ 3, TEXT("Strike, light kick") },
		{ 4, TEXT("Strike, strong kick") },
		{ 5, TEXT("Front grapple, light punch") },
		{ 6, TEXT("Front grapple, strong punch") },
		{ 7, TEXT("Front grapple, light kick") },
		{ 8, TEXT("Front grapple, strong kick") },
		{ 9, TEXT("Front grapple, light throw") },
		{ 10, TEXT("Front grapple, strong throw") },
		{ 15, TEXT("Rear grapple, light punch") },
		{ 17, TEXT("Rear grapple, light throw") },
		{ 18, TEXT("Rear grapple, strong punch") },
		{ 19, TEXT("Rear grapple, kick") },
		{ 20, TEXT("Rear grapple, strong throw") },
		{ 21, TEXT("Running at his front, punch") },
		{ 27, TEXT("Running at his front, punch with stick") },
		{ 24, TEXT("Running at his back, punch") },
		{ 30, TEXT("Running at his back, punch with stick") },
		{ 33, TEXT("Running counter, punch") },
		{ 22, TEXT("Running at his front, kick") },
		{ 28, TEXT("Running at his front, kick with stick") },
		{ 25, TEXT("Running at his back, kick") },
		{ 31, TEXT("Running at his back, kick with stick") },
		{ 34, TEXT("Running counter, kick") },
		{ 23, TEXT("Running at his front, grapple") },
		{ 29, TEXT("Running at his front, grapple with stick") },
		{ 26, TEXT("Running at his back, grapple") },
		{ 32, TEXT("Running at his back, grapple with stick") },
		{ 35, TEXT("Running counter, grapple") },
		{ 281, TEXT("Running setup, front") },
		{ 283, TEXT("Running setup, counter") },
		{ 72, TEXT("Taunt, standing") },
		{ 76, TEXT("Taunt, corner") },
		{ 77, TEXT("Taunt, apron") },
		{ 78, TEXT("On the ground, punch") },
		{ 79, TEXT("On the ground, kick") },
		{ 84, TEXT("On the ground face up, running grapple") },
		{ 87, TEXT("On the ground face up, running strike") },
		{ 96, TEXT("On the ground face down, running grapple") },
		{ 99, TEXT("On the ground face down, running strike") },
		{ 80, TEXT("On the ground face up, grapple at the head") },
		{ 83, TEXT("On the ground face up, grapple at the feet") },
		{ 86, TEXT("On the ground face up, grapple at the right hand") },
		{ 89, TEXT("On the ground face up, grapple at the left hand") },
		{ 92, TEXT("On the ground face down, grapple at the head") },
		{ 95, TEXT("On the ground face down, grapple at the feet") },
		{ 98, TEXT("On the ground face down, grapple at the right hand") },
		{ 101, TEXT("On the ground face down, grapple at the left hand") },
		{ 102, TEXT("Sitting, front, punch") },
		{ 105, TEXT("Sitting, front, running punch") },
		{ 103, TEXT("Sitting, front, kick") },
		{ 106, TEXT("Sitting, front, running kick") },
		{ 104, TEXT("Sitting, front, grapple") },
		{ 107, TEXT("Sitting, front, running grapple") },
		{ 108, TEXT("Sitting, back, punch") },
		{ 111, TEXT("Sitting, back, running punch") },
		{ 109, TEXT("Sitting, back, kick") },
		{ 112, TEXT("Sitting, back, running kick") },
		{ 110, TEXT("Sitting, back, grapple") },
		{ 113, TEXT("Sitting, back, running grapple") },
		{ 124, TEXT("Corner, front, light punch") },
		{ 125, TEXT("Corner, front, strong punch") },
		{ 126, TEXT("Corner, front, light kick") },
		{ 127, TEXT("Corner, front, strong kick") },
		{ 128, TEXT("Corner, front, light throw") },
		{ 129, TEXT("Corner, front, strong throw") },
		{ 130, TEXT("Corner, back, light punch") },
		{ 131, TEXT("Corner, back, strong punch") },
		{ 132, TEXT("Corner, back, light kick") },
		{ 133, TEXT("Corner, back, strong kick") },
		{ 134, TEXT("Corner, back, light throw") },
		{ 135, TEXT("Corner, back, strong throw") },
		{ 116, TEXT("Corner, front, running punch") },
		{ 117, TEXT("Corner, front, running kick") },
		{ 118, TEXT("Corner, front, running grapple") },
		{ 121, TEXT("Corner, back, running punch") },
		{ 122, TEXT("Corner, back, running kick") },
		{ 123, TEXT("Corner, back, running grapple") },
		{ 168, TEXT("Ropes, stick into the ring, punch") },
		{ 169, TEXT("Ropes, stick to the outside, punch") },
		{ 141, TEXT("Middle rope, punch") },
		{ 144, TEXT("Middle rope, running punch") },
		{ 186, TEXT("Ring to apron, stick into the ring, punch") },
		{ 187, TEXT("Ring to apron, stick to the outside, punch") },
		{ 176, TEXT("Ring to apron, running punch") },
		{ 170, TEXT("Ropes, stick into the ring, kick") },
		{ 171, TEXT("Ropes, stick to the outside, kick") },
		{ 142, TEXT("Middle rope, kick") },
		{ 145, TEXT("Middle rope, running kick") },
		{ 188, TEXT("Ring to apron, stick into the ring, kick") },
		{ 189, TEXT("Ring to apron, stick to the outside, kick") },
		{ 177, TEXT("Ring to apron, running kick") },
		{ 172, TEXT("Ropes, stick into the ring, grapple") },
		{ 173, TEXT("Ropes, stick to the outside, grapple") },
		{ 143, TEXT("Middle rope, grapple") },
		{ 146, TEXT("Middle rope, running grapple") },
		{ 190, TEXT("Ring to apron, stick into the ring, grapple") },
		{ 191, TEXT("Ring to apron, stick to the outside, grapple") },
		{ 178, TEXT("Ring to apron, running grapple") },
		{ 192, TEXT("Apron to ring, stick into the ring, punch") },
		{ 193, TEXT("Apron to ring, stick to the outside, punch") },
		{ 194, TEXT("Apron to ring, stick into the ring, kick") },
		{ 195, TEXT("Apron to ring, stick to the outside, kick") },
		{ 196, TEXT("Apron to ring, stick into the ring, grapple") },
		{ 197, TEXT("Apron to ring, stick to the outside, grapple") },
		{ 366, TEXT("Ringside to apron, front") },
		{ 367, TEXT("Ringside to apron, back") },
		{ 204, TEXT("Getting up, punch") },
		{ 205, TEXT("Getting up, kick") },
		{ 368, TEXT("Corner recoil, strike") },
		{ 369, TEXT("Corner recoil, grapple") },
		{ 370, TEXT("Rope recoil, strike") },
		{ 371, TEXT("Rope recoil, grapple") },
		{ 251, TEXT("Barricade, punch") },
		{ 254, TEXT("Barricade, running punch") },
		{ 257, TEXT("Apron side, punch") },
		{ 260, TEXT("Apron side, running punch") },
		{ 252, TEXT("Barricade, kick") },
		{ 255, TEXT("Barricade, running kick") },
		{ 258, TEXT("Apron side, kick") },
		{ 261, TEXT("Apron side, running kick") },
		{ 253, TEXT("Barricade, grapple") },
		{ 256, TEXT("Barricade, running grapple") },
		{ 259, TEXT("Apron side, grapple") },
		{ 262, TEXT("Apron side, running grapple") },
		{ 265, TEXT("Leaning on the barricade, grapple") },
		{ 266, TEXT("Leaning on the barricade, running punch") },
		{ 267, TEXT("Leaning on the barricade, running kick") },
		{ 268, TEXT("Leaning on the barricade, running grapple") },
		{ 271, TEXT("Sitting at the barricade, grapple") },
		{ 274, TEXT("Sitting at the barricade, running grapple") },
		{ 387, TEXT("Ladder, both on top") },
		{ 388, TEXT("Ladder, from below") },
		{ 224, TEXT("Tag team, front grapple") },
		{ 225, TEXT("Tag team, partner behind him in a lock-up") },
		{ 226, TEXT("Tag team, partner behind him in a waist lock") },
		{ 227, TEXT("Tag team, corner front") },
		{ 228, TEXT("Tag team, corner back") },
		{ 229, TEXT("Tag team, ropes") },
		{ 230, TEXT("Tag team, ring to apron") },
		{ 231, TEXT("Tag team, apron to ring front") },
		{ 232, TEXT("Tag team, apron to ring back") },
		{ 233, TEXT("Two for one, punch") },
		{ 234, TEXT("Two for one, running punch") },
		{ 235, TEXT("Two for one, kick") },
		{ 236, TEXT("Two for one, running kick") },
		{ 237, TEXT("Two for one, grapple") },
		{ 238, TEXT("Two for one, running grapple") },
	};

	const TCHAR* const SyncFieldsA[] = { TEXT("SyncAnimationA"), TEXT("BigDamageSyncAnimationA"), TEXT("CriticalSyncAnimationA") };
	const TCHAR* const SyncFieldsB[] = { TEXT("SyncAnimationB"), TEXT("BigDamageSyncAnimationB"), TEXT("CriticalSyncAnimationB") };

	FString FieldOf(const FAnimTableFields& Fields, bool bReach, int32 Role)
	{
		if (Role == EMoveRole::ConnectAttacker || (bReach && Role == EMoveRole::Attacker))
		{
			return SyncFieldsA[0];
		}
		if (Role == EMoveRole::ConnectOpponent || (bReach && Role == EMoveRole::Opponent))
		{
			return SyncFieldsB[0];
		}
		return Fields.Montages[Role];
	}

	const FAnimTableFields* FieldsOf(const FString& Table)
	{
		for (const FAnimTableFields& Fields : AnimTables)
		{
			if (Table == Fields.Table)
			{
				return &Fields;
			}
		}
		return nullptr;
	}

	UDataTable* LoadTable(const FString& Folder, const FString& Name)
	{
		return AEWTables::Load(FSoftObjectPath(TableRoot + Folder + TEXT("/") + Name + TEXT(".") + Name));
	}

	bool StepInto(const UScriptStruct*& Struct, uint8*& Row, FString& Name)
	{
		FString Outer;
		FString Inner;
		while (Name.Split(TEXT("."), &Outer, &Inner))
		{
			const FStructProperty* Property = CastField<FStructProperty>(AEWTables::FindField(Struct, Outer));
			if (!Property)
			{
				return false;
			}
			Row = Property->ContainerPtrToValuePtr<uint8>(Row);
			Struct = Property->Struct;
			Name = Inner;
		}
		return true;
	}

	FString PathInField(const UScriptStruct* Struct, const uint8* RowMemory, FString Name)
	{
		uint8* Row = const_cast<uint8*>(RowMemory);
		FProperty* Property = !Name.IsEmpty() && StepInto(Struct, Row, Name) ? AEWTables::FindField(Struct, Name) : nullptr;
		if (const FSoftObjectProperty* Soft = CastField<FSoftObjectProperty>(Property))
		{
			return Soft->GetPropertyValue_InContainer(Row).ToSoftObjectPath().ToString();
		}
		if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Property))
		{
			const UObject* Value = Object->GetObjectPropertyValue_InContainer(Row);
			return Value ? Value->GetPathName() : FString();
		}
		return FString();
	}

	bool SetObject(const UScriptStruct* Struct, uint8* Row, FString Name, UObject* Value)
	{
		const FObjectPropertyBase* Object = StepInto(Struct, Row, Name) ? CastField<FObjectPropertyBase>(AEWTables::FindField(Struct, Name)) : nullptr;
		if (!Object || (Value && !Value->IsA(Object->PropertyClass)))
		{
			return false;
		}
		Object->SetObjectPropertyValue_InContainer(Row, Value);
		return true;
	}

	const TCHAR* const PlayCueClass = TEXT("/CriWare/AnimNotify_PlayAtomCue.PlayAtomCue_C");

	const TSharedPtr<FJsonObject>& NotifyData(bool bSounds = false)
	{
		static TSharedPtr<FJsonObject> Both[2];
		TSharedPtr<FJsonObject>& Data = Both[bSounds ? 1 : 0];
		if (!Data.IsValid())
		{
			Data = MakeShared<FJsonObject>();
			const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("AEWModdingTools"));
			FString Text;
			TSharedPtr<FJsonObject> Root;
			if (Plugin.IsValid() && FFileHelper::LoadFileToString(Text, *(Plugin->GetBaseDir() / TEXT("Resources/AnimImporter") / (bSounds ? TEXT("SequenceSounds.json") : TEXT("MontageNotifies.json"))))
				&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid())
			{
				Data = Root;
			}
		}
		return Data;
	}

	bool NotifiesOf(const FString& Montage, float& OutLength, const TArray<TSharedPtr<FJsonValue>>*& Out, bool bSounds = false)
	{
		const TSharedPtr<FJsonObject>* All = nullptr;
		const TSharedPtr<FJsonObject>* One = nullptr;
		if (!NotifyData(bSounds)->TryGetObjectField(TEXT("montages"), All) || !(*All)->TryGetObjectField(Montage, One) || !(*One)->TryGetArrayField(TEXT("ns"), Out))
		{
			return false;
		}
		OutLength = float((*One)->GetNumberField(TEXT("l")));
		return true;
	}

	FString ClassPathOf(const TSharedPtr<FJsonObject>& Notify, bool bSounds = false)
	{
		const TArray<TSharedPtr<FJsonValue>>* Classes = nullptr;
		const int32 Index = int32(Notify->GetNumberField(TEXT("c")));
		return NotifyData(bSounds)->TryGetArrayField(TEXT("classes"), Classes) && Classes->IsValidIndex(Index) ? (*Classes)[Index]->AsString() : FString();
	}

	float FirstTime(const FString& Montage, const FString& ClassPart, bool bMiddle)
	{
		float Length = 0.f;
		const TArray<TSharedPtr<FJsonValue>>* Notifies = nullptr;
		if (!Montage.IsEmpty() && NotifiesOf(Montage, Length, Notifies))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Notifies)
			{
				const TSharedPtr<FJsonObject> Notify = Value->AsObject();
				if (Notify.IsValid() && ClassPathOf(Notify).EndsWith(ClassPart))
				{
					double Duration = 0.0;
					Notify->TryGetNumberField(TEXT("d"), Duration);
					return float(Notify->GetNumberField(TEXT("t")) + (bMiddle ? Duration * 0.5 : 0.0));
				}
			}
		}
		return -1.f;
	}

	EMoveEnding::Type EndingOf(const FString& Montage, float& OutLength)
	{
		const TArray<TSharedPtr<FJsonValue>>* Notifies = nullptr;
		if (Montage.IsEmpty() || !NotifiesOf(Montage, OutLength, Notifies))
		{
			return EMoveEnding::Any;
		}
		double Last = -1.0;
		FString Pose;
		for (const TSharedPtr<FJsonValue>& Value : *Notifies)
		{
			const TSharedPtr<FJsonObject> Notify = Value->AsObject();
			const TSharedPtr<FJsonObject>* Fields = nullptr;
			if (Notify.IsValid() && ClassPathOf(Notify).EndsWith(TEXT("BP_AnimNotify_AnimPose_C")) && Notify->GetNumberField(TEXT("t")) >= Last)
			{
				Last = Notify->GetNumberField(TEXT("t"));
				Pose = TEXT("Stand");
				if (Notify->TryGetObjectField(TEXT("p"), Fields))
				{
					(*Fields)->TryGetStringField(TEXT("AnimPoseType"), Pose);
				}
			}
		}
		Pose.RemoveFromStart(TEXT("EAnimPoseType::"));
		return Pose == TEXT("FaceUp") ? EMoveEnding::FaceUp : Pose == TEXT("FaceDown") ? EMoveEnding::FaceDown
			: Pose == TEXT("Stand") || Pose == TEXT("StandUp") || Pose == TEXT("Groggy") ? EMoveEnding::Standing : EMoveEnding::Other;
	}

	UObject* Quietly(const FString& Path)
	{
		return StaticLoadObject(UObject::StaticClass(), nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	bool SetFromJson(FProperty* Property, void* Address, const TSharedPtr<FJsonValue>& Value)
	{
		if (!Value.IsValid() || Value->IsNull())
		{
			return true;
		}
		if (const FBoolProperty* Bool = CastField<FBoolProperty>(Property))
		{
			Bool->SetPropertyValue(Address, Value->AsBool());
			return true;
		}
		FNumericProperty* Underlying = nullptr;
		if (const UEnum* Enum = AEWTables::GetEnum(Property, Underlying))
		{
			const int64 Number = Value->Type == EJson::String ? Enum->GetValueByNameString(Value->AsString()) : int64(Value->AsNumber());
			if (Number == INDEX_NONE)
			{
				return false;
			}
			Underlying->SetIntPropertyValue(Address, Number);
			return true;
		}
		if (const FNumericProperty* Numeric = CastField<FNumericProperty>(Property))
		{
			if (Numeric->IsFloatingPoint())
			{
				Numeric->SetFloatingPointPropertyValue(Address, Value->AsNumber());
			}
			else
			{
				Numeric->SetIntPropertyValue(Address, int64(Value->AsNumber()));
			}
			return true;
		}
		if (const FNameProperty* Name = CastField<FNameProperty>(Property))
		{
			Name->SetPropertyValue(Address, FName(*Value->AsString()));
			return true;
		}
		if (const FStrProperty* String = CastField<FStrProperty>(Property))
		{
			String->SetPropertyValue(Address, Value->AsString());
			return true;
		}
		if (const FSoftObjectProperty* Soft = CastField<FSoftObjectProperty>(Property))
		{
			Soft->SetPropertyValue(Address, FSoftObjectPtr(FSoftObjectPath(Value->AsString())));
			return true;
		}
		if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Property))
		{
			UObject* Found = Quietly(Value->AsString());
			if (!Found || !Found->IsA(Object->PropertyClass))
			{
				return false;
			}
			Object->SetObjectPropertyValue(Address, Found);
			return true;
		}
		if (const FArrayProperty* Array = CastField<FArrayProperty>(Property))
		{
			if (Value->Type != EJson::Array)
			{
				return false;
			}
			const TArray<TSharedPtr<FJsonValue>>& Items = Value->AsArray();
			FScriptArrayHelper Helper(Array, Address);
			Helper.Resize(Items.Num());
			bool bGood = true;
			for (int32 i = 0; i < Items.Num(); ++i)
			{
				bGood &= SetFromJson(Array->Inner, Helper.GetRawPtr(i), Items[i]);
			}
			return bGood;
		}
		if (const FStructProperty* Struct = CastField<FStructProperty>(Property))
		{
			if (Value->Type == EJson::String && Struct->Struct == TBaseStructure<FSoftClassPath>::Get())
			{
				*static_cast<FSoftClassPath*>(Address) = FSoftClassPath(Value->AsString());
				return true;
			}
			if (Value->Type == EJson::Array)
			{
				const TArray<TSharedPtr<FJsonValue>>& Items = Value->AsArray();
				const auto At = [&Items](int32 i) { return Items.IsValidIndex(i) ? float(Items[i]->AsNumber()) : 0.f; };
				if (Struct->Struct == TBaseStructure<FVector>::Get())
				{
					*static_cast<FVector*>(Address) = FVector(At(0), At(1), At(2));
					return true;
				}
				if (Struct->Struct == TBaseStructure<FRotator>::Get())
				{
					*static_cast<FRotator*>(Address) = FRotator(At(0), At(1), At(2));
					return true;
				}
				if (Struct->Struct == TBaseStructure<FVector2D>::Get())
				{
					*static_cast<FVector2D*>(Address) = FVector2D(At(0), At(1));
					return true;
				}
				if (Struct->Struct == TBaseStructure<FLinearColor>::Get())
				{
					*static_cast<FLinearColor*>(Address) = FLinearColor(At(0), At(1), At(2), At(3));
					return true;
				}
				return false;
			}
			if (Value->Type == EJson::Object)
			{
				bool bGood = true;
				for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : Value->AsObject()->Values)
				{
					FProperty* Inner = FindFProperty<FProperty>(Struct->Struct, *Field.Key);
					bGood &= Inner && SetFromJson(Inner, Inner->ContainerPtrToValuePtr<void>(Address), Field.Value);
				}
				return bGood;
			}
		}
		return false;
	}

	void Keep(UDataTable* Table, FName Row, const AEWTables::FRowBuffer& Data, const FString& Label, TArray<UPackage*>& Packages, TArray<FString>& Log)
	{
		AEWTables::ReplaceRow(Table, Row, Data);
		AEWOwnership::SetOwner(Table, Row, Label);
		Packages.AddUnique(Table->GetOutermost());
		Log.Add(FString::Printf(TEXT("  %s: row %s"), *Table->GetName(), *Row.ToString()));
	}

	bool Set(const UScriptStruct* Struct, uint8* Row, const FString& Name, const FString& Value, TArray<FString>& Log)
	{
		FString Error;
		if (AEWTables::SetByText(Struct, Row, Name, Value, Error))
		{
			return true;
		}
		Log.Add(TEXT("ERROR: ") + Error);
		return false;
	}
}

const TArray<TSharedPtr<FMoveTemplate>>& MoveMaker::Templates()
{
	static TArray<TSharedPtr<FMoveTemplate>> Out;
	if (Out.Num() > 0)
	{
		return Out;
	}
	const UDataTable* Moves = LoadTable(TEXT("Moves"), TEXT("DT_MovesSituation"));
	if (!Moves || !Moves->GetRowStruct())
	{
		return Out;
	}
	const UScriptStruct* Struct = Moves->GetRowStruct();
	TMap<FString, UDataTable*> Loaded;
	TSet<FString> Damaging;
	if (const UDataTable* Damage = LoadTable(TEXT("AOn"), TEXT("DT_AOnTable")))
	{
		for (const TPair<FName, uint8*>& Pair : Damage->GetRowMap())
		{
			Damaging.Add(FPackageName::ObjectPathToObjectName(PathInField(Damage->GetRowStruct(), Pair.Value, TEXT("AttackMontage"))));
		}
	}
	for (const TPair<FName, uint8*>& Pair : Moves->GetRowMap())
	{
		int64 Index = 0;
		int64 Row = 0;
		const FString Path = PathInField(Struct, Pair.Value, TEXT("DataTable"));
		const FString Table = FPackageName::ObjectPathToObjectName(Path);
		const FAnimTableFields* Fields = FieldsOf(Table);
		if (!Fields || !AEWTables::GetInt(Struct, Pair.Value, TEXT("DataIndex"), Index) || !AEWTables::GetInt(Struct, Pair.Value, TEXT("DT_ID"), Row)
			|| !AEWTables::GetAsText(Struct, Pair.Value, TEXT("EnableMovesMenu")).ToBool())
		{
			continue;
		}
		UDataTable*& Source = Loaded.FindOrAdd(Table);
		if (!Source)
		{
			Source = AEWTables::Load(FSoftObjectPath(Path));
		}
		uint8* const* Animations = Source ? Source->GetRowMap().Find(FName(*FString::Printf(TEXT("%lld"), Row))) : nullptr;
		if (!Animations)
		{
			continue;
		}
		TSharedPtr<FMoveTemplate> Template = MakeShared<FMoveTemplate>();
		Template->Index = int32(Index);
		Template->Name = AEWTables::GetAsText(Struct, Pair.Value, TEXT("MovesName"));
		Template->Table = Table;
		int64 Category = 0;
		AEWTables::GetInt(Struct, Pair.Value, TEXT("MovesCategory"), Category);
		Template->Category = int32(Category);
		bool bWhole = true;
		for (int32 Role = 0; Role < EMoveRole::ConnectAttacker; ++Role)
		{
			const FString Field = Fields->Montages[Role];
			Template->Montages[Role] = FPackageName::ObjectPathToObjectName(PathInField(Source->GetRowStruct(), *Animations, Field));
			if (Role >= EMoveRole::ReversalAttacker && Template->Montages[Role].IsEmpty() && !Field.IsEmpty())
			{
				Template->Montages[Role] = FPackageName::ObjectPathToObjectName(PathInField(Source->GetRowStruct(), *Animations, TEXT("LS") + Field));
			}
			bWhole &= Role >= EMoveRole::ReversalAttacker || Field.IsEmpty() || !Template->Montages[Role].IsEmpty();
		}
		const FString SyncA = FPackageName::ObjectPathToObjectName(PathInField(Source->GetRowStruct(), *Animations, SyncFieldsA[0]));
		const FString SyncB = FPackageName::ObjectPathToObjectName(PathInField(Source->GetRowStruct(), *Animations, SyncFieldsB[0]));
		if (!SyncA.IsEmpty() && !SyncB.IsEmpty())
		{
			const FString& Attack = Template->Montages[EMoveRole::Attacker];
			Template->bStartsAtOnce = Attack == SyncA;
			Template->bReach = Template->bStartsAtOnce || Attack.Contains(TEXT("_Rc_")) || Attack.EndsWith(TEXT("_Rc")) || !Damaging.Contains(Attack);
			Template->Montages[Template->bReach ? EMoveRole::Attacker : EMoveRole::ConnectAttacker] = SyncA;
			Template->Montages[Template->bReach ? EMoveRole::Opponent : EMoveRole::ConnectOpponent] = SyncB;
		}
		if (bWhole)
		{
			float OpponentLength = 0.f;
			EndingOf(Template->Montages[EMoveRole::Attacker], Template->Length);
			Template->Ending = EndingOf(Template->Montages[EMoveRole::Opponent], OpponentLength);
			Out.Add(Template);
		}
	}
	Out.Sort([](const TSharedPtr<FMoveTemplate>& A, const TSharedPtr<FMoveTemplate>& B) { return A->Name < B->Name; });
	return Out;
}

TSharedPtr<FMoveTemplate> MoveMaker::FindTemplate(int32 Index)
{
	const TSharedPtr<FMoveTemplate>* Found = Templates().FindByPredicate([Index](const TSharedPtr<FMoveTemplate>& Template) { return Template->Index == Index; });
	return Found ? *Found : nullptr;
}

const TArray<TSharedPtr<FMoveType>>& MoveMaker::Types()
{
	static TArray<TSharedPtr<FMoveType>> Out;
	if (Out.Num() == 0 && Templates().Num() > 0)
	{
		TSet<int32> Used;
		for (const TSharedPtr<FMoveTemplate>& Template : Templates())
		{
			Used.Add(Template->Category);
		}
		const auto Add = [](int32 Category, const FString& Name)
		{
			TSharedPtr<FMoveType> Type = MakeShared<FMoveType>();
			Type->Category = Category;
			Type->Name = Name;
			Out.Add(Type);
		};
		Add(0, TEXT("Any type"));
		for (const FTypeName& Type : TypeNames)
		{
			if (Used.Remove(Type.Category) > 0)
			{
				Add(Type.Category, Type.Name);
			}
		}
		Used.Sort([](int32 A, int32 B) { return A < B; });
		for (const int32 Category : Used)
		{
			Add(Category, FString::Printf(TEXT("Category %d"), Category));
		}
	}
	return Out;
}

bool MoveMaker::Fits(const FMoveTemplate& Template, int32 Category, EMoveEnding::Type Ending)
{
	return (Category <= 0 || Template.Category == Category) && (Ending == EMoveEnding::Any || Template.Ending == Ending);
}

TSharedPtr<FMoveTemplate> MoveMaker::TypicalTemplate(int32 Category, EMoveEnding::Type Ending)
{
	TArray<TSharedPtr<FMoveTemplate>> Fitting = Templates().FilterByPredicate([=](const TSharedPtr<FMoveTemplate>& Template) { return Fits(*Template, Category, Ending); });
	const TArray<TSharedPtr<FMoveTemplate>> WithReversal = Fitting.FilterByPredicate([](const TSharedPtr<FMoveTemplate>& Template) { return Template->ReversalParts() > 0; });
	if (WithReversal.Num() > 0)
	{
		Fitting = WithReversal;
	}
	Fitting.Sort([](const TSharedPtr<FMoveTemplate>& A, const TSharedPtr<FMoveTemplate>& B) { return A->Length != B->Length ? A->Length < B->Length : A->Index < B->Index; });
	return Fitting.Num() > 0 ? Fitting[Fitting.Num() / 2] : nullptr;
}

const TCHAR* MoveMaker::RoleName(int32 Role)
{
	const TCHAR* const Names[] = { TEXT("A"), TEXT("B"), TEXT("C"), TEXT("RevA"), TEXT("RevB"), TEXT("RevC"), TEXT("HitA"), TEXT("HitB") };
	return Role >= 0 && Role < EMoveRole::Count ? Names[Role] : TEXT("");
}

const TCHAR* MoveMaker::RoleTitle(int32 Role)
{
	const TCHAR* const Titles[] = { TEXT("wrestler"), TEXT("opponent"), TEXT("partner"), TEXT("wrestler in the reversal"), TEXT("opponent in the reversal"),
		TEXT("partner in the reversal"), TEXT("wrestler when the strike connects"), TEXT("opponent when the strike connects") };
	return Role >= 0 && Role < EMoveRole::Count ? Titles[Role] : TEXT("");
}

const TCHAR* MoveMaker::EndingName(int32 Ending)
{
	const TCHAR* const Names[] = { TEXT("Any"), TEXT("Face up"), TEXT("Face down"), TEXT("Standing"), TEXT("Other (corner, ropes, sitting)") };
	return Ending >= 0 && Ending < EMoveEnding::Count ? Names[Ending] : TEXT("");
}

FString FMoveTemplate::Label() const
{
	return FString::Printf(TEXT("%s  (%d, %.1f s%s%s)"), *Name, Index, Length, Ending == EMoveEnding::Any ? TEXT("") : TEXT(", "),
		Ending == EMoveEnding::Any ? TEXT("") : *FString(MoveMaker::EndingName(Ending)).ToLower());
}

float MoveMaker::ImpactTime(const FMoveTemplate& Template, bool bReversal)
{
	const TCHAR* const Damage = TEXT("BP_AnimNotify_DA_C");
	return bReversal ? FirstTime(Template.Montages[EMoveRole::ReversalAttacker], Damage, false)
		: Template.Parts() > 1 ? FirstTime(Template.Montages[EMoveRole::Opponent], Damage, false)
		: FirstTime(Template.Montages[EMoveRole::Attacker], TEXT("BP_AnimNotifyState_AOn_C"), true);
}

float MoveMaker::Moved(float Time, float OldImpact, float NewImpact, float OldLength, float NewLength)
{
	const bool bFit = OldImpact > 0.f && OldImpact < OldLength && NewImpact > 0.f && NewImpact < NewLength;
	const float New = !bFit ? Time * NewLength / OldLength
		: Time <= OldImpact ? Time * NewImpact / OldImpact
		: NewImpact + (Time - OldImpact) * (NewLength - NewImpact) / (OldLength - OldImpact);
	return FMath::Clamp(New, 0.f, NewLength);
}

TArray<FMadeEntry> MoveMaker::AllMade()
{
	TArray<FMadeEntry> Out;
	const UDataTable* Moves = LoadTable(TEXT("Moves/New"), TEXT("DT_MovesSituation_New"));
	if (!Moves || !Moves->GetRowStruct())
	{
		return Out;
	}
	for (const FAnimTableFields& Fields : AnimTables)
	{
		const UDataTable* Table = LoadTable(TEXT("Animation/New"), FString(Fields.Table) + TEXT("_New"));
		if (!Table || !Table->GetRowStruct())
		{
			continue;
		}
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			uint8* const* Move = Moves->GetRowMap().Find(Pair.Key);
			if (!Move || !Pair.Key.ToString().IsNumeric())
			{
				continue;
			}
			for (const FString& Field : { FString(SyncFieldsA[0]), FString(Fields.Montages[EMoveRole::Attacker]) })
			{
				const FString Path = PathInField(Table->GetRowStruct(), Pair.Value, Field);
				const FString Folder = FPackageName::GetLongPackagePath(FPackageName::ObjectPathToPackageName(Path));
				const FString Set = FPackageName::GetShortName(Folder);
				if (Path.IsEmpty() || !FPackageName::DoesPackageExist(Folder / (TEXT("PAL_") + Set)))
				{
					continue;
				}
				int64 Category = 0;
				AEWTables::GetInt(Moves->GetRowStruct(), *Move, TEXT("MovesCategory"), Category);
				const FTypeName* Type = Algo::FindBy(TypeNames, int32(Category), &FTypeName::Category);
				FMadeEntry& Entry = Out.AddDefaulted_GetRef();
				Entry.Id = FCString::Atoi(*Pair.Key.ToString());
				Entry.Name = AEWTables::GetString(Moves->GetRowStruct(), *Move, TEXT("MovesName"));
				Entry.Type = Type ? FString(Type->Name) : FString::Printf(TEXT("Category %lld"), Category);
				Entry.Set = Set;
				Entry.Montage = Path;
				break;
			}
		}
	}
	return Out;
}

bool MoveMaker::FindMade(UAnimMontage* Montage, FMadeMove& Out)
{
	const FString Folder = FPackageName::GetLongPackagePath(Montage->GetOutermost()->GetName()) + TEXT("/");
	for (const FAnimTableFields& Fields : AnimTables)
	{
		const UDataTable* Table = LoadTable(TEXT("Animation/New"), FString(Fields.Table) + TEXT("_New"));
		if (!Table || !Table->GetRowStruct())
		{
			continue;
		}
		const UScriptStruct* Struct = Table->GetRowStruct();
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			const auto Own = [&](const FString& Field) -> UAnimMontage*
			{
				const FString Path = Field.IsEmpty() ? FString() : PathInField(Struct, Pair.Value, Field);
				return Path.StartsWith(Folder) ? Cast<UAnimMontage>(Quietly(Path)) : nullptr;
			};
			FMadeMove Move;
			for (int32 Role = 0; Role < EMoveRole::ConnectAttacker; ++Role)
			{
				Move.Montages[Role] = Own(Fields.Montages[Role]);
			}
			UAnimMontage* SyncA = Own(SyncFieldsA[0]);
			UAnimMontage* SyncB = Own(SyncFieldsB[0]);
			const bool bReach = SyncA && (!Move.Montages[EMoveRole::Attacker] || Move.Montages[EMoveRole::Attacker] == SyncA);
			if (SyncA)
			{
				Move.Montages[bReach ? EMoveRole::Attacker : EMoveRole::ConnectAttacker] = SyncA;
			}
			if (SyncB)
			{
				Move.Montages[bReach ? EMoveRole::Opponent : EMoveRole::ConnectOpponent] = SyncB;
			}
			bool bHere = false;
			for (const UAnimMontage* Candidate : Move.Montages)
			{
				bHere |= Candidate == Montage;
			}
			if (!bHere || !Pair.Key.ToString().IsNumeric())
			{
				continue;
			}
			Move.Id = FCString::Atoi(*Pair.Key.ToString());
			const UDataTable* Moves = LoadTable(TEXT("Moves/New"), TEXT("DT_MovesSituation_New"));
			uint8* const* Row = Moves ? Moves->GetRowMap().Find(Pair.Key) : nullptr;
			if (!Row)
			{
				continue;
			}
			int64 Category = 0;
			AEWTables::GetInt(Moves->GetRowStruct(), *Row, TEXT("MovesCategory"), Category);
			Move.Category = int32(Category);
			int64 Unlock = 0;
			AEWTables::GetInt(Moves->GetRowStruct(), *Row, TEXT("UnlockUniqueID"), Unlock);
			Move.UnlockId = int32(Unlock);
			Move.Name = AEWTables::GetAsText(Moves->GetRowStruct(), *Row, TEXT("MovesName"));
			Out = Move;
			return true;
		}
	}
	return false;
}

bool MoveMaker::Rename(int32 Id, const FString& Name, TArray<UPackage*>& Packages, TArray<FString>& Log)
{
	UDataTable* Moves = LoadTable(TEXT("Moves/New"), TEXT("DT_MovesSituation_New"));
	const FName Row(*FString::FromInt(Id));
	uint8* const* Old = Moves ? Moves->GetRowMap().Find(Row) : nullptr;
	if (!Old)
	{
		Log.Add(FString::Printf(TEXT("ERROR: move %d isn't in the table any more."), Id));
		return false;
	}
	int64 UnlockNumber = 0;
	AEWTables::GetInt(Moves->GetRowStruct(), *Old, TEXT("UnlockUniqueID"), UnlockNumber);
	const FName UnlockRow = AEWTables::UnlockRowName(UnlockNumber);
	UDataTable* Unlock = LoadTable(TEXT("Unlockable/New"), TEXT("DT_UnlockableItemParam_InGameMotion"));
	uint8* const* Item = Unlock ? Unlock->GetRowMap().Find(UnlockRow) : nullptr;
	if (!Item)
	{
		Log.Add(FString::Printf(TEXT("ERROR: the unlock item %s of move %d isn't in the table any more."), *UnlockRow.ToString(), Id));
		return false;
	}
	if (AEWTables::GetString(Moves->GetRowStruct(), *Old, TEXT("MovesName")).Equals(Name) && AEWTables::GetString(Unlock->GetRowStruct(), *Item, TEXT("DisplayText")).Equals(Name))
	{
		return true;
	}
	AEWTables::FRowBuffer Data(Moves->GetRowStruct(), *Old);
	AEWTables::FRowBuffer Shown(Unlock->GetRowStruct(), *Item);
	if (!Set(Moves->GetRowStruct(), Data.Memory, TEXT("MovesName"), Name, Log)
		|| !Set(Unlock->GetRowStruct(), Shown.Memory, TEXT("DisplayText"), AEWTables::InvText(Name), Log))
	{
		return false;
	}
	AEWTables::ReplaceRow(Moves, Row, Data);
	AEWTables::ReplaceRow(Unlock, UnlockRow, Shown);
	Packages.AddUnique(Moves->GetOutermost());
	Packages.AddUnique(Unlock->GetOutermost());
	for (UDataTable* Whole : { LoadTable(TEXT("Moves"), TEXT("DT_MovesSituation")), LoadTable(TEXT("Unlockable"), TEXT("DT_UnlockableItemParam")) })
	{
		if (Whole)
		{
			AEWTables::RefreshComposite(Whole);
			Packages.AddUnique(Whole->GetOutermost());
		}
	}
	Log.Add(FString::Printf(TEXT("  move %d is now called \"%s\""), Id, *Name));
	return true;
}

static int32 GiveEvents(UAnimSequenceBase* Target, const FString& SourceName, float SourceImpact, float TargetImpact, bool bSounds, TArray<FString>& Log)
{
	float SourceLength = 0.f;
	const TArray<TSharedPtr<FJsonValue>>* Notifies = nullptr;
	if (!NotifiesOf(SourceName, SourceLength, Notifies, bSounds) || SourceLength <= 0.f)
	{
		Log.Add(FString::Printf(TEXT("warning: the %s of %s are not known, %s has none."), bSounds ? TEXT("sounds") : TEXT("events"), *SourceName, *Target->GetName()));
		return 0;
	}
	const float Length = Target->SequenceLength;
	const bool bFit = SourceImpact > 0.f && SourceImpact < SourceLength && TargetImpact > 0.f && TargetImpact < Length;
	const auto Moved = [=](float Time) { return MoveMaker::Moved(Time, SourceImpact, TargetImpact, SourceLength, Length); };

	Target->Notifies.Reset();
	Target->AnimNotifyTracks.Reset();
	TSet<FString> Missing;
	for (const TSharedPtr<FJsonValue>& Value : *Notifies)
	{
		const TSharedPtr<FJsonObject> Data = Value->AsObject();
		if (!Data.IsValid())
		{
			continue;
		}
		const FString Path = ClassPathOf(Data, bSounds);
		double Duration = 0.0;
		const bool bState = Data->TryGetNumberField(TEXT("d"), Duration);
		const float Start = Moved(float(Data->GetNumberField(TEXT("t"))));
		UClass* Class = Path.StartsWith(TEXT("native:")) ? FindObject<UClass>(ANY_PACKAGE, *Path.RightChop(7)) : Cast<UClass>(Quietly(Path));
		if (!Path.IsEmpty() && (!Class || !Class->IsChildOf(bState ? UAnimNotifyState::StaticClass() : UAnimNotify::StaticClass())))
		{
			Missing.Add(FPackageName::ObjectPathToObjectName(Path));
			continue;
		}
		UObject* Notify = Class ? NewObject<UObject>(Target, Class, NAME_None, RF_Transactional) : nullptr;
		const TSharedPtr<FJsonObject>* Fields = nullptr;
		bool bUseless = false;
		if (Notify && Data->TryGetObjectField(TEXT("p"), Fields))
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Field : (*Fields)->Values)
			{
				FProperty* Property = Class->FindPropertyByName(*Field.Key);
				if (!Property || !SetFromJson(Property, Property->ContainerPtrToValuePtr<void>(Notify), Field.Value))
				{
					Missing.Add(Class->GetName() + TEXT(".") + Field.Key);
					bUseless |= CastField<FObjectPropertyBase>(Property) != nullptr && !Path.Contains(TEXT("MotionEnd"));
				}
			}
		}
		if (bUseless)
		{
			continue;
		}
		const int32 Track = int32(Data->GetNumberField(TEXT("tr")));
		while (Target->AnimNotifyTracks.Num() <= Track)
		{
			Target->AnimNotifyTracks.Add(FAnimNotifyTrack(FName(*FString::FromInt(Target->AnimNotifyTracks.Num() + 1)), FLinearColor::White));
		}
		double Branching = 0.0;
		Data->TryGetNumberField(TEXT("bp"), Branching);
		FAnimNotifyEvent& Event = Target->Notifies.AddDefaulted_GetRef();
		Event.Guid = FGuid::NewGuid();
		Event.Link(Target, Start);
		Event.TriggerTimeOffset = GetTriggerTimeOffsetForType(Target->CalculateOffsetForNotify(Start));
		Event.TrackIndex = Track;
		Event.MontageTickType = Branching > 0.0 ? EMontageNotifyTickType::BranchingPoint : EMontageNotifyTickType::Queued;
		Event.Notify = Cast<UAnimNotify>(Notify);
		Event.NotifyStateClass = Cast<UAnimNotifyState>(Notify);
		FString Name;
		if (Event.NotifyStateClass)
		{
			const float End = Moved(float(Data->GetNumberField(TEXT("t")) + Duration));
			Event.SetDuration(FMath::Max(End - Start, 0.f));
			Event.EndLink.Link(Target, Start + Event.GetDuration());
			Name = Event.NotifyStateClass->GetNotifyName();
		}
		else if (Event.Notify)
		{
			Name = Event.Notify->GetNotifyName();
		}
		else
		{
			Data->TryGetStringField(TEXT("nm"), Name);
		}
		Event.NotifyName = FName(*Name);
	}
	Log.Add(FString::Printf(TEXT("  %s: %d %s of %s, %s"), *Target->GetName(), Target->Notifies.Num(), bSounds ? TEXT("sounds") : TEXT("events"), *SourceName,
		bFit ? *FString::Printf(TEXT("the hit moved from %.2f to %.2f s"), SourceImpact, TargetImpact) : TEXT("stretched to the new length")));
	if (Missing.Num() > 0)
	{
		Log.Add(TEXT("  not in this project, left out: ") + FString::Join(Missing.Array(), TEXT(", ")));
	}
	return Target->Notifies.Num();
}

int32 MoveMaker::GiveNotifies(UAnimMontage* Target, const FString& SourceName, float SourceImpact, float TargetImpact, TArray<FString>& Log)
{
	return GiveEvents(Target, SourceName, SourceImpact, TargetImpact, false, Log);
}

int32 MoveMaker::GiveSounds(UAnimSequence* Target, const FString& SourceMontage, float SourceImpact, float TargetImpact, TArray<FString>& Log)
{
	return GiveEvents(Target, SourceMontage, SourceImpact, TargetImpact, true, Log);
}

TArray<FMoveSound> MoveMaker::SoundsFor(const FString& SourceMontage, int32 Role, float SourceImpact, float TargetImpact, float TargetLength, float FileFps)
{
	TArray<FMoveSound> Out;
	float SourceLength = 0.f;
	const TArray<TSharedPtr<FJsonValue>>* Notifies = nullptr;
	if (SourceMontage.IsEmpty() || !NotifiesOf(SourceMontage, SourceLength, Notifies, true) || SourceLength <= 0.f)
	{
		return Out;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Notifies)
	{
		const TSharedPtr<FJsonObject> Data = Value->AsObject();
		if (!Data.IsValid())
		{
			continue;
		}
		FMoveSound Sound;
		Sound.Role = Role;
		Sound.Frame = FMath::RoundToInt(Moved(float(Data->GetNumberField(TEXT("t"))), SourceImpact, TargetImpact, SourceLength, TargetLength) * FileFps);
		Sound.Sound = ClassPathOf(Data, true);
		const TSharedPtr<FJsonObject>* Fields = nullptr;
		if (Sound.Sound == PlayCueClass && (!Data->TryGetObjectField(TEXT("p"), Fields) || !(*Fields)->TryGetStringField(TEXT("Sound"), Sound.Sound)))
		{
			continue;
		}
		Out.Add(Sound);
	}
	return Out;
}

FString MoveMaker::SoundIn(const FAnimNotifyEvent& Event)
{
	if (!Event.Notify)
	{
		return FString();
	}
	const FString Path = Event.Notify->GetClass()->GetPathName();
	if (Path == PlayCueClass)
	{
		const FObjectPropertyBase* Field = CastField<FObjectPropertyBase>(Event.Notify->GetClass()->FindPropertyByName(TEXT("Sound")));
		const UObject* Cue = Field ? Field->GetObjectPropertyValue_InContainer(Event.Notify) : nullptr;
		return Cue ? Cue->GetPathName() : FString();
	}
	return Path.Contains(TEXT("/AnimNotify/Sound/")) ? Path : FString();
}

FString MoveMaker::SoundName(const FString& Sound)
{
	FString Name = FPackageName::GetShortName(FPackageName::ObjectPathToPackageName(Sound));
	Name.RemoveFromStart(TEXT("BP_"));
	return Name;
}

bool MoveMaker::AddSound(UAnimSequence* Sequence, const FString& Sound, float Time, TArray<FString>& Log)
{
	if (Sound.IsEmpty() || Time < 0.f || Time > Sequence->SequenceLength + 0.02f)
	{
		Log.Add(Sound.IsEmpty() ? FString(TEXT("warning: a sound without a name was left out."))
			: FString::Printf(TEXT("warning: %s was left out, its frame lies outside %s."), *SoundName(Sound), *Sequence->GetName()));
		return false;
	}
	const float At = FMath::Min(Time, Sequence->SequenceLength);
	UObject* Loaded = Quietly(Sound);
	UClass* Class = Cast<UClass>(Loaded);
	const FObjectPropertyBase* Field = nullptr;
	if (Loaded && !Class)
	{
		Class = Cast<UClass>(Quietly(PlayCueClass));
		Field = Class ? CastField<FObjectPropertyBase>(Class->FindPropertyByName(TEXT("Sound"))) : nullptr;
		Class = Field && Loaded->IsA(Field->PropertyClass) ? Class : nullptr;
	}
	if (!Class || !Class->IsChildOf(UAnimNotify::StaticClass()))
	{
		Log.Add(FString::Printf(TEXT("warning: %s was left out, it isn't in this project."), *SoundName(Sound)));
		return false;
	}
	if (Sequence->AnimNotifyTracks.Num() == 0)
	{
		Sequence->AnimNotifyTracks.Add(FAnimNotifyTrack(TEXT("1"), FLinearColor::White));
	}
	UAnimNotify* Notify = NewObject<UAnimNotify>(Sequence, Class, NAME_None, RF_Transactional);
	if (Field)
	{
		Field->SetObjectPropertyValue_InContainer(Notify, Loaded);
	}
	FAnimNotifyEvent& Event = Sequence->Notifies.AddDefaulted_GetRef();
	Event.Guid = FGuid::NewGuid();
	Event.Link(Sequence, At);
	Event.TriggerTimeOffset = GetTriggerTimeOffsetForType(Sequence->CalculateOffsetForNotify(At));
	Event.Notify = Notify;
	Event.NotifyName = FName(*Notify->GetNotifyName());
	return true;
}

static TArray<FString> MontagesIn(const FAnimTableFields& Fields, const UScriptStruct* Struct, const uint8* Row)
{
	TArray<FString> Names;
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(SyncFieldsA); ++Index)
	{
		Names.Add(SyncFieldsA[Index]);
		Names.Add(SyncFieldsB[Index]);
	}
	for (const TCHAR* Field : Fields.Montages)
	{
		if (*Field)
		{
			Names.Add(Field);
			Names.Add(TEXT("LS") + FString(Field));
		}
	}
	TArray<FString> Out;
	for (const FString& Name : Names)
	{
		const FString Path = PathInField(Struct, Row, Name);
		if (!Path.IsEmpty())
		{
			Out.AddUnique(FPackageName::ObjectPathToPackageName(Path));
		}
	}
	return Out;
}

TSet<FString> MoveMaker::MontagesOfOthers(int32 Id)
{
	const FName Own(*FString::FromInt(Id));
	TSet<FString> Out;
	for (const FAnimTableFields& Fields : AnimTables)
	{
		const UDataTable* Table = LoadTable(TEXT("Animation/New"), FString(Fields.Table) + TEXT("_New"));
		if (!Table || !Table->GetRowStruct())
		{
			continue;
		}
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			if (Id <= 0 || Pair.Key != Own)
			{
				Out.Append(MontagesIn(Fields, Table->GetRowStruct(), Pair.Value));
			}
		}
	}
	return Out;
}

void MoveMaker::PlanRows(int32 Id, const FString& SetFolder, FAEWDeletePlan& Plan)
{
	const FName Row(*FString::FromInt(Id));
	UDataTable* Moves = LoadTable(TEXT("Moves"), TEXT("DT_MovesSituation"));
	UDataTable* MovesNew = LoadTable(TEXT("Moves/New"), TEXT("DT_MovesSituation_New"));
	UDataTable* Damage = LoadTable(TEXT("AOn/New"), TEXT("DT_AOnTable_New"));
	Plan.Composites = { Moves, LoadTable(TEXT("Unlockable"), TEXT("DT_UnlockableItemParam")), LoadTable(TEXT("AOn"), TEXT("DT_AOnTable")) };
	for (const FAnimTableFields& Fields : AnimTables)
	{
		UDataTable* Table = LoadTable(TEXT("Animation/New"), FString(Fields.Table) + TEXT("_New"));
		uint8* const* Data = Table && Table->GetRowStruct() ? Table->GetRowMap().Find(Row) : nullptr;
		if (Data && MontagesIn(Fields, Table->GetRowStruct(), *Data).ContainsByPredicate([&SetFolder](const FString& Montage) { return Montage.StartsWith(SetFolder + TEXT("/")); }))
		{
			Plan.AddRow(Table, Row);
			Plan.Composites.Add(LoadTable(TEXT("Animation"), Fields.Table));
		}
	}
	int64 UnlockId = 0;
	uint8* const* Move = MovesNew && MovesNew->GetRowStruct() ? MovesNew->GetRowMap().Find(Row) : nullptr;
	if (Move && AEWTables::GetInt(MovesNew->GetRowStruct(), *Move, TEXT("UnlockUniqueID"), UnlockId) && UnlockId > 0)
	{
		bool bShared = false;
		for (const UDataTable* Table : { Moves, MovesNew })
		{
			for (const TPair<FName, uint8*>& Pair : Table ? Table->GetRowMap() : TMap<FName, uint8*>())
			{
				int64 Other = 0;
				bShared |= Pair.Key != Row && AEWTables::GetInt(Table->GetRowStruct(), Pair.Value, TEXT("UnlockUniqueID"), Other) && Other == UnlockId;
			}
		}
		if (!bShared)
		{
			Plan.AddRow(LoadTable(TEXT("Unlockable/New"), TEXT("DT_UnlockableItemParam_InGameMotion")), AEWTables::UnlockRowName(UnlockId));
		}
	}
	Plan.AddRow(MovesNew, Row);
	if (Damage && Damage->GetRowStruct())
	{
		for (const TPair<FName, uint8*>& Pair : Damage->GetRowMap())
		{
			if (Plan.Packages.Contains(FPackageName::ObjectPathToPackageName(PathInField(Damage->GetRowStruct(), Pair.Value, TEXT("AttackMontage")))))
			{
				Plan.AddRow(Damage, Pair.Key);
			}
		}
	}
}

void MoveMaker::SuggestIds(int32& OutMoveId, int32& OutUnlockId)
{
	const UAnimImporterSettings* S = GetDefault<UAnimImporterSettings>();
	const TArray<const UDataTable*> Moves = { LoadTable(TEXT("Moves"), TEXT("DT_MovesSituation")), LoadTable(TEXT("Moves/New"), TEXT("DT_MovesSituation_New")) };
	TArray<const UDataTable*> Rows = Moves;
	for (const FAnimTableFields& Fields : AnimTables)
	{
		Rows.Add(LoadTable(TEXT("Animation/New"), FString(Fields.Table) + TEXT("_New")));
	}
	TSet<int64> UsedMoves;
	for (const UDataTable* Table : Rows)
	{
		if (!Table)
		{
			continue;
		}
		for (const TPair<FName, uint8*>& Pair : Table->GetRowMap())
		{
			if (Pair.Key.ToString().IsNumeric())
			{
				UsedMoves.Add(FCString::Atoi(*Pair.Key.ToString()));
			}
		}
	}
	TSet<int64> UsedUnlocks = AEWTables::CollectInts(Moves, TEXT("UnlockUniqueID"));
	UsedUnlocks.Append(AEWTables::CollectInts({ LoadTable(TEXT("Unlockable"), TEXT("DT_UnlockableItemParam")), LoadTable(TEXT("Unlockable/New"), TEXT("DT_UnlockableItemParam_InGameMotion")) }, TEXT("UniqueID")));
	OutMoveId = static_cast<int32>(AEWTables::FirstFree(UsedMoves, S->FirstMoveID, S->LastMoveID));
	OutUnlockId = static_cast<int32>(AEWTables::FirstFree(UsedUnlocks, S->FirstUnlockID, S->LastUnlockID));
}

bool MoveMaker::AddRows(const FMoveRequest& Request, TArray<UPackage*>& Packages, TArray<FString>& Log)
{
	const TSharedPtr<FMoveTemplate> Template = FindTemplate(Request.Template);
	const FAnimTableFields* Fields = Template.IsValid() ? FieldsOf(Template->Table) : nullptr;
	UDataTable* Moves = LoadTable(TEXT("Moves"), TEXT("DT_MovesSituation"));
	UDataTable* MovesNew = LoadTable(TEXT("Moves/New"), TEXT("DT_MovesSituation_New"));
	UDataTable* Unlock = LoadTable(TEXT("Unlockable"), TEXT("DT_UnlockableItemParam"));
	UDataTable* UnlockNew = LoadTable(TEXT("Unlockable/New"), TEXT("DT_UnlockableItemParam_InGameMotion"));
	UDataTable* Damage = LoadTable(TEXT("AOn"), TEXT("DT_AOnTable"));
	UDataTable* DamageNew = LoadTable(TEXT("AOn/New"), TEXT("DT_AOnTable_New"));
	UDataTable* Animations = Fields ? LoadTable(TEXT("Animation"), Template->Table) : nullptr;
	UDataTable* AnimationsNew = Fields ? LoadTable(TEXT("Animation/New"), Template->Table + TEXT("_New")) : nullptr;
	if (!Moves || !MovesNew || !Unlock || !UnlockNew || !Damage || !DamageNew || !Animations || !AnimationsNew || !Request.Montages[EMoveRole::Attacker])
	{
		Log.Add(TEXT("ERROR: no rows added, the move to copy or one of the move tables (or its _New table) is missing."));
		return false;
	}
	UAnimMontage* Hitting = Request.Montages[EMoveRole::Attacker];
	const UScriptStruct* MoveStruct = Moves->GetRowStruct();
	const UScriptStruct* AnimStruct = Animations->GetRowStruct();
	const UScriptStruct* DamageStruct = Damage->GetRowStruct();
	const FName TemplateRow(*FString::FromInt(Request.Template));
	uint8* const* OldMove = Moves->GetRowMap().Find(TemplateRow);
	int64 OldAnimId = 0;
	uint8* const* OldAnim = OldMove && AEWTables::GetInt(MoveStruct, *OldMove, TEXT("DT_ID"), OldAnimId)
		? Animations->GetRowMap().Find(FName(*FString::Printf(TEXT("%lld"), OldAnimId))) : nullptr;
	if (!OldAnim)
	{
		Log.Add(TEXT("ERROR: no rows added, the move to copy has no animation row."));
		return false;
	}

	int32 Id = 0;
	for (const TPair<FName, uint8*>& Pair : AnimationsNew->GetRowMap())
	{
		if (MovesNew->GetRowMap().Contains(Pair.Key) && PathInField(AnimStruct, Pair.Value, FieldOf(*Fields, Template->bReach, EMoveRole::Attacker)) == Hitting->GetPathName())
		{
			Id = FCString::Atoi(*Pair.Key.ToString());
		}
	}
	const bool bUpdate = Id > 0;
	int32 FreeId = 0;
	int32 FreeUnlockId = 0;
	SuggestIds(FreeId, FreeUnlockId);
	if (!bUpdate)
	{
		Id = Request.Id > 0 ? Request.Id : FreeId;
	}
	const FName Row(*FString::FromInt(Id));
	if (Id <= 0 || (!bUpdate && (Moves->GetRowMap().Contains(Row) || MovesNew->GetRowMap().Contains(Row) || Animations->GetRowMap().Contains(Row) || AnimationsNew->GetRowMap().Contains(Row))))
	{
		Log.Add(FString::Printf(TEXT("ERROR: no rows added, move ID %d is already used."), Id));
		return false;
	}
	const UAnimImporterSettings* S = GetDefault<UAnimImporterSettings>();
	int64 UnlockNumber = 0;
	if (bUpdate)
	{
		AEWTables::GetInt(MoveStruct, MovesNew->GetRowMap()[Row], TEXT("UnlockUniqueID"), UnlockNumber);
	}
	if (UnlockNumber <= 0)
	{
		UnlockNumber = Request.UnlockId > 0 ? Request.UnlockId : FreeUnlockId;
		TSet<int64> Used = AEWTables::CollectInts({ Unlock, UnlockNew }, TEXT("UniqueID"));
		Used.Append(AEWTables::CollectInts({ Moves, MovesNew }, TEXT("UnlockUniqueID")));
		if (UnlockNumber <= 0 || Used.Contains(UnlockNumber))
		{
			Log.Add(FString::Printf(TEXT("ERROR: no rows added, unlock ID %lld is already used."), UnlockNumber));
			return false;
		}
		if (UnlockNumber < S->FirstUnlockID || UnlockNumber > S->LastUnlockID)
		{
			Log.Add(FString::Printf(TEXT("warning: unlock ID %lld is outside the mod range %d-%d."), UnlockNumber, S->FirstUnlockID, S->LastUnlockID));
		}
	}
	if (!bUpdate && (Id < S->FirstMoveID || Id > S->LastMoveID))
	{
		Log.Add(FString::Printf(TEXT("warning: move ID %d is outside the mod range %d-%d."), Id, S->FirstMoveID, S->LastMoveID));
	}

	const FString OldMontage = PathInField(AnimStruct, *OldAnim, FieldOf(*Fields, Template->bReach, EMoveRole::Attacker));
	const FString ReversalField = Fields->Montages[EMoveRole::ReversalOpponent];
	const FString OldReversal = PathInField(AnimStruct, *OldAnim, ReversalField);
	AEWTables::FRowBuffer Anim(AnimStruct, bUpdate ? AnimationsNew->GetRowMap()[Row] : *OldAnim);
	bool bGood = true;
	for (int32 Role = 0; Role < EMoveRole::Count; ++Role)
	{
		if (!Request.Montages[Role])
		{
			continue;
		}
		bGood &= SetObject(AnimStruct, Anim.Memory, FieldOf(*Fields, Template->bReach, Role), Request.Montages[Role]);
		if (Role >= EMoveRole::ReversalAttacker && Role <= EMoveRole::ReversalPartner)
		{
			SetObject(AnimStruct, Anim.Memory, TEXT("LS") + FString(Fields->Montages[Role]), Request.Montages[Role]);
		}
	}
	if (Request.Montages[EMoveRole::ReversalOpponent])
	{
		for (const TCHAR* Field : ReversalStarts)
		{
			AEWTables::SetByText(AnimStruct, Anim.Memory, Field, TEXT("0.0"));
		}
	}
	UAnimMontage* PairA = Request.Montages[Template->bReach ? EMoveRole::Attacker : EMoveRole::ConnectAttacker];
	UAnimMontage* PairB = Request.Montages[Template->bReach ? EMoveRole::Opponent : EMoveRole::ConnectOpponent];
	if ((PairA && PairB) || !bUpdate)
	{
		for (const TCHAR* Field : SyncFieldsA)
		{
			SetObject(AnimStruct, Anim.Memory, Field, PairA);
		}
		for (const TCHAR* Field : SyncFieldsB)
		{
			SetObject(AnimStruct, Anim.Memory, Field, PairB);
		}
	}
	if (Template->bStartsAtOnce)
	{
		bGood &= SetObject(AnimStruct, Anim.Memory, Fields->Montages[EMoveRole::Attacker], Hitting);
	}

	AEWTables::FRowBuffer Move(MoveStruct, bUpdate ? MovesNew->GetRowMap()[Row] : *OldMove);
	const FString UnlockId = FString::Printf(TEXT("%lld"), UnlockNumber);
	bGood = bGood && Set(MoveStruct, Move.Memory, TEXT("DataIndex"), FString::FromInt(Id), Log) && Set(MoveStruct, Move.Memory, TEXT("DT_ID"), FString::FromInt(Id), Log)
		&& Set(MoveStruct, Move.Memory, TEXT("MovesName"), Request.Name, Log) && Set(MoveStruct, Move.Memory, TEXT("EnableTranslation"), TEXT("False"), Log)
		&& Set(MoveStruct, Move.Memory, TEXT("UnlockUniqueID"), UnlockId, Log) && Set(MoveStruct, Move.Memory, TEXT("Montage_ID"), FString::Printf(TEXT("%s_%05d_000"), ClipGroup, Id), Log);

	int64 OldUnlockNumber = 0;
	AEWTables::GetInt(MoveStruct, *OldMove, TEXT("UnlockUniqueID"), OldUnlockNumber);
	uint8* const* OldUnlock = Unlock->GetRowMap().Find(AEWTables::UnlockRowName(OldUnlockNumber));
	if (!OldUnlock)
	{
		Log.Add(TEXT("ERROR: no rows added, the move to copy has no unlock row."));
		return false;
	}
	AEWTables::FRowBuffer Item(Unlock->GetRowStruct(), *OldUnlock);
	bGood = bGood && Set(Unlock->GetRowStruct(), Item.Memory, TEXT("UniqueID"), UnlockId, Log)
		&& Set(Unlock->GetRowStruct(), Item.Memory, TEXT("DisplayText"), AEWTables::InvText(Request.Name), Log);
	AEWTables::MakeUnlocked(Unlock->GetRowStruct(), Item.Memory);
	if (!bGood)
	{
		Log.Add(TEXT("ERROR: no rows added, a field of the tables is not as expected."));
		return false;
	}

	Log.Add(FString::Printf(TEXT("move %d \"%s\", a copy of %s"), Id, *Request.Name, *Template->Label()));
	Keep(AnimationsNew, Row, Anim, Request.Label, Packages, Log);
	Keep(MovesNew, Row, Move, Request.Label, Packages, Log);
	Keep(UnlockNew, AEWTables::UnlockRowName(UnlockNumber), Item, Request.Label, Packages, Log);

	const auto AddDamage = [&](UAnimMontage* Montage, const FString& Old, const FString& RowName)
	{
		const FName New(*RowName);
		if (!Montage || DamageNew->GetRowMap().Contains(New))
		{
			return true;
		}
		for (const TPair<FName, uint8*>& Pair : DamageNew->GetRowMap())
		{
			if (PathInField(DamageStruct, Pair.Value, TEXT("AttackMontage")) == Montage->GetPathName())
			{
				return true;
			}
		}
		for (const TPair<FName, uint8*>& Pair : TMap<FName, uint8*>(Damage->GetRowMap()))
		{
			if (!Old.IsEmpty() && PathInField(DamageStruct, Pair.Value, TEXT("AttackMontage")) == Old)
			{
				AEWTables::FRowBuffer Hit(DamageStruct, Pair.Value);
				SetObject(DamageStruct, Hit.Memory, TEXT("AttackMontage"), Montage);
				Keep(DamageNew, New, Hit, Request.Label, Packages, Log);
				return true;
			}
		}
		return false;
	};
	const FString Clean = AnimImporter::CleanName(Request.Name);
	if (!AddDamage(Hitting, OldMontage, FString::Printf(TEXT("%s_%d"), *Clean, Id)))
	{
		Log.Add(Template->bReach ? TEXT("  no damage row of its own: the reach that comes first has it.") : TEXT("  no damage row: the move to copy has none either."));
	}
	UAnimMontage* Countering = Request.Montages[EMoveRole::ReversalOpponent];
	const FString ReversalRow = FString::Printf(TEXT("%s_%d_Rev"), *Clean, Id);
	if (!AddDamage(Countering, OldReversal, ReversalRow) && !AddDamage(Countering, PathInField(AnimStruct, *OldAnim, TEXT("LS") + ReversalField), ReversalRow))
	{
		Log.Add(TEXT("  no damage row for the reversal: the one of the move to copy has none either."));
	}
	for (UDataTable* Whole : { Animations, Moves, Unlock, Damage })
	{
		AEWTables::RefreshComposite(Whole);
		Packages.AddUnique(Whole->GetOutermost());
	}
	return true;
}
