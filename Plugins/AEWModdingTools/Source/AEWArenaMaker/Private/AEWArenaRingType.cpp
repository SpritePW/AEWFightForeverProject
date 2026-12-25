#include "AEWArenaTools.h"
#include "AEWArenaMakerSettings.h"
#include "AEWPackaging.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "ScopedTransaction.h"
#include "FileHelpers.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "AssetRegistryModule.h"
#include "Engine/World.h"
#include "Engine/PrimaryAssetLabel.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/DataTable.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "PhysicsEngine/BoxElem.h"
#include "StaticMeshResources.h"
#include "Components/SceneComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/LineBatchComponent.h"
#include "Components/ChildActorComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/ConvexElem.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "UObject/UnrealType.h"
#include "UObject/Package.h"
#include "UObject/GCObject.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Engine/CollisionProfile.h"
#include "Engine/Texture2D.h"
#include "Components/MeshComponent.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/SCS_Node.h"
#include "Engine/InheritableComponentHandler.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "EdGraphSchema_K2.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EditorStyleSet.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/SWindow.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "Misc/ScopedSlowTask.h"
#include "ObjectTools.h"

#define LOCTEXT_NAMESPACE "AEWArenaRingType"

DEFINE_LOG_CATEGORY_STATIC(LogAEWRingType, Log, All);

namespace
{
	const FName RsRingTypeTag(TEXT("AEWShapeRing"));
	bool RsSyncRingBlueprint(UWorld* World, AActor*& Ring, FString& OutNote);
	int32 RsClearRingBlueprintGraphs(UBlueprint* Blueprint);
	FString RsApplyEditParams(AActor* Ring, AActor* Look);
	bool RsPreviewTick(float);
	FString RsArenaFolder(const UWorld* World);
	FString RsArenaName(const UWorld* World);
	void RsUnwrapActorTree(AActor* Actor, int32 Depth);
	bool RsLookColor(AActor* Look, const FString& Name, FLinearColor& Out);
	FString RsRefreshCage(UWorld* World, AActor*& Ring, AActor* Look);
	UObject* RsLookObject(AActor* Look, const FString& Name);
	const FName RsPartTag(TEXT("AEWShapePart"));
	const TCHAR* RsOrigPrefix = TEXT("AEWShapeOrig=");
	const TCHAR* RsOrigClassPrefix = TEXT("AEWShapeOrigClass=");
	const TCHAR* RsRingClassName = TEXT("BP_Ring_C");
	const TCHAR* RsStageCollisionTable = TEXT("/Game/GameData/Assets/DataTable/StageCollision/DT_StageCollision.DT_StageCollision");
	const TCHAR* RsWallBoxClassPath = TEXT("/Game/GameData/Assets/Character/ActorComponents/BP_StageCollisionBox.BP_StageCollisionBox_C");
	const TCHAR* RsWallCapsuleClassPath = TEXT("/Game/GameData/Assets/Character/ActorComponents/BP_StageCollisionCapsule.BP_StageCollisionCapsule_C");

	enum class ERsKind : uint8 { Center, Side, Corner };

	const int32 RsTriangleSides = 3;
	const float RsTriangleFlatSide = 180.f;
	const float RsRopeToMatEdge = 64.f;
	const float RsStepBeyondMat = 8.f;
	const float RsStepOutsideRopes = 98.3f;
	const int32 RsDroppedSquareSide = 0;
	const int32 RsDroppedSquareCorner = 2;
	const FName RsDroppedTag(TEXT("AEWShapeDropped"));
	const float RsTriangleFence = 271.f;
	const float RsRopesToTriangleFence = 51.f;

	struct FRsShapeMap
	{
		float SquareRopes = 312.f;
		float ShapeRopes = 312.f;
		float SquareSides[4] = { 0.f, 90.f, 180.f, 270.f };
		float SquareCorners[4] = { 45.f, 135.f, 225.f, 315.f };
		int32 Sides = 6;
		float TanHalfStep = 0.57735027f;
		float CosHalfStep = 0.86602540f;
		float RopeAngle = 120.f;
		float ShapeSides[8];
		float ShapeCorners[8];
		int32 ShapeSideOfSquareSide[4];
		int32 ShapeCornerOfSquareCorner[4];
		int32 SquareSideOfShapeSide[8];
		int32 SquareCornerOfShapeCorner[8];
		bool bShapeSideIsNew[8];
		bool bShapeCornerIsNew[8];
	};

	float RsNormalizeDegrees(float Angle)
	{
		Angle = FMath::Fmod(Angle, 360.f);
		return Angle < 0.f ? Angle + 360.f : Angle;
	}

	float RsDeltaDegrees(float Angle, float Reference)
	{
		float Delta = RsNormalizeDegrees(Angle - Reference);
		return Delta > 180.f ? Delta - 360.f : Delta;
	}

	FVector2D RsDirection(float Degrees)
	{
		const float Radians = FMath::DegreesToRadians(Degrees);
		return FVector2D(FMath::Cos(Radians), FMath::Sin(Radians));
	}

	float RsMapCornerAngle(float Angle, float RopeAngle)
	{
		const float Sign = Angle < 0.f ? -1.f : 1.f;
		const float Magnitude = FMath::Abs(Angle);
		const float Mapped = Magnitude <= 135.f ? Magnitude * (RopeAngle / 135.f)
												: RopeAngle + (Magnitude - 135.f) * ((180.f - RopeAngle) / 45.f);
		return Sign * Mapped;
	}

	void RsAssignNearest(const float* FromAngles, int32 NumFrom, const float* ToAngles, int32 NumTo, int32* OutToOfFrom, int32* OutFromOfTo,
		bool* OutToIsNew)
	{
		for (int32 ToIndex = 0; ToIndex < NumTo; ++ToIndex)
		{
			OutFromOfTo[ToIndex] = INDEX_NONE;
			OutToIsNew[ToIndex] = true;
		}
		for (int32 FromIndex = 0; FromIndex < NumFrom; ++FromIndex)
		{
			int32 Best = INDEX_NONE;
			float BestDistance = 0.f;
			for (int32 ToIndex = 0; ToIndex < NumTo; ++ToIndex)
			{
				if (OutFromOfTo[ToIndex] != INDEX_NONE)
				{
					continue;
				}
				const float Distance = FMath::Abs(RsDeltaDegrees(ToAngles[ToIndex], FromAngles[FromIndex]));
				if (Best == INDEX_NONE || Distance < BestDistance - 0.01f)
				{
					Best = ToIndex;
					BestDistance = Distance;
				}
			}
			OutToOfFrom[FromIndex] = Best;
			OutFromOfTo[Best] = FromIndex;
			OutToIsNew[Best] = false;
		}
		for (int32 ToIndex = 0; ToIndex < NumTo; ++ToIndex)
		{
			if (OutFromOfTo[ToIndex] != INDEX_NONE)
			{
				continue;
			}
			int32 Best = INDEX_NONE;
			float BestDistance = 0.f;
			for (int32 FromIndex = 0; FromIndex < NumFrom; ++FromIndex)
			{
				const float Distance = FMath::Abs(RsDeltaDegrees(ToAngles[OutToOfFrom[FromIndex]], ToAngles[ToIndex]));
				if (Best == INDEX_NONE || Distance < BestDistance - 0.01f)
				{
					Best = FromIndex;
					BestDistance = Distance;
				}
			}
			OutFromOfTo[ToIndex] = Best;
		}
	}

	void RsAssignTriangle(FRsShapeMap& Map)
	{
		const int32 SideOfSquareSide[4] = { 2, 2, 0, 1 };
		const int32 CornerOfSquareCorner[4] = { 1, 2, 0, 0 };
		const int32 SquareSideOfSide[RsTriangleSides] = { 2, 3, 1 };
		const int32 SquareCornerOfCorner[RsTriangleSides] = { 3, 0, 1 };
		for (int32 Index = 0; Index < 4; ++Index)
		{
			Map.ShapeSideOfSquareSide[Index] = SideOfSquareSide[Index];
			Map.ShapeCornerOfSquareCorner[Index] = CornerOfSquareCorner[Index];
		}
		for (int32 Index = 0; Index < RsTriangleSides; ++Index)
		{
			Map.SquareSideOfShapeSide[Index] = SquareSideOfSide[Index];
			Map.SquareCornerOfShapeCorner[Index] = SquareCornerOfCorner[Index];
			Map.bShapeSideIsNew[Index] = false;
			Map.bShapeCornerIsNew[Index] = false;
		}
	}

	bool RsIsDroppedPosition(const FRsShapeMap& Map, bool bSide, int32 SquareIndex)
	{
		return Map.Sides == RsTriangleSides && SquareIndex == (bSide ? RsDroppedSquareSide : RsDroppedSquareCorner);
	}

	bool RsHangsOnDroppedPart(const AActor* Ring, const USceneComponent* Component)
	{
		for (const USceneComponent* Current = Component; Current && Current->GetOwner() == Ring; Current = Current->GetAttachParent())
		{
			if (Current->ComponentTags.Contains(RsDroppedTag))
			{
				return true;
			}
		}
		return false;
	}

	FRsShapeMap RsMakeShapeMap(float SquareRopes, float ShapeRopes, float Rotation, int32 Sides)
	{
		FRsShapeMap Map;
		Map.Sides = (Sides == RsTriangleSides || Sides == 4 || Sides == 8) ? Sides : 6;
		Map.TanHalfStep = FMath::Tan(PI / Map.Sides);
		Map.CosHalfStep = FMath::Cos(PI / Map.Sides);
		Map.RopeAngle = 90.f + 180.f / Map.Sides;
		Map.SquareRopes = SquareRopes;
		Map.ShapeRopes = ShapeRopes;
		const float Step = 360.f / Map.Sides;
		const float First = Rotation + (Map.Sides == RsTriangleSides ? RsTriangleFlatSide : 0.f);
		for (int32 Index = 0; Index < Map.Sides; ++Index)
		{
			Map.ShapeSides[Index] = RsNormalizeDegrees(First + Step * Index);
			Map.ShapeCorners[Index] = RsNormalizeDegrees(First + Step * 0.5f + Step * Index);
		}
		if (Map.Sides == RsTriangleSides)
		{
			RsAssignTriangle(Map);
			return Map;
		}
		RsAssignNearest(
			Map.SquareSides, 4, Map.ShapeSides, Map.Sides, Map.ShapeSideOfSquareSide, Map.SquareSideOfShapeSide, Map.bShapeSideIsNew);
		RsAssignNearest(Map.SquareCorners, 4, Map.ShapeCorners, Map.Sides, Map.ShapeCornerOfSquareCorner, Map.SquareCornerOfShapeCorner,
			Map.bShapeCornerIsNew);
		return Map;
	}

	ERsKind RsClassifyPosition(const FVector& Local, int32& OutIndex)
	{
		OutIndex = INDEX_NONE;
		const float Distance = FVector2D(Local.X, Local.Y).Size();
		if (Distance < 150.f)
		{
			return ERsKind::Center;
		}
		const float Angle = RsNormalizeDegrees(FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X)));
		for (int32 Index = 0; Index < 4; ++Index)
		{
			if (FMath::Abs(RsDeltaDegrees(Angle, 90.f * Index)) <= 22.5f)
			{
				OutIndex = Index;
				return ERsKind::Side;
			}
		}
		for (int32 Index = 0; Index < 4; ++Index)
		{
			if (FMath::Abs(RsDeltaDegrees(Angle, 45.f + 90.f * Index)) < 22.5f)
			{
				OutIndex = Index;
				return ERsKind::Corner;
			}
		}
		return ERsKind::Center;
	}

	FTransform RsMapSidePart(const FRsShapeMap& Map, const FTransform& Local, float SquareAngle, float ShapeAngle, float& OutTangentScale)
	{
		const FVector Location = Local.GetLocation();
		const FVector2D SquareNormal = RsDirection(SquareAngle);
		const FVector2D SquareTangent(-SquareNormal.Y, SquareNormal.X);
		const FVector2D ShapeNormal = RsDirection(ShapeAngle);
		const FVector2D ShapeTangent(-ShapeNormal.Y, ShapeNormal.X);
		const FVector2D Location2D(Location.X, Location.Y);
		const float NormalOffset = FVector2D::DotProduct(Location2D, SquareNormal);
		const float TangentOffset = FVector2D::DotProduct(Location2D, SquareTangent);
		const float ShapeNormalOffset = NormalOffset + (Map.ShapeRopes - Map.SquareRopes);
		OutTangentScale = NormalOffset > 1.f ? FMath::Clamp((ShapeNormalOffset * Map.TanHalfStep) / NormalOffset, 0.05f, 2.f) : 1.f;
		const FVector2D Mapped2D = ShapeNormal * ShapeNormalOffset + ShapeTangent * (TangentOffset * OutTangentScale);
		FTransform Result = Local;
		Result.SetLocation(FVector(Mapped2D.X, Mapped2D.Y, Location.Z));
		Result.SetRotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(ShapeAngle - SquareAngle)) * Local.GetRotation());
		return Result;
	}

	FTransform RsMapCornerPart(const FRsShapeMap& Map, const FTransform& Local, float SquareAngle, float ShapeAngle)
	{
		const FVector Location = Local.GetLocation();
		const FVector2D SquareOutward = RsDirection(SquareAngle);
		const FVector2D SquareAcross(-SquareOutward.Y, SquareOutward.X);
		const FVector2D ShapeOutward = RsDirection(ShapeAngle);
		const FVector2D ShapeAcross(-ShapeOutward.Y, ShapeOutward.X);
		const FVector2D SquareCorner = SquareOutward * (Map.SquareRopes * 1.41421356f);
		const FVector2D ShapeCorner = ShapeOutward * (Map.ShapeRopes / Map.CosHalfStep);
		const FVector2D FromCorner = FVector2D(Location.X, Location.Y) - SquareCorner;
		const float Distance = FromCorner.Size();
		const float Theta = FMath::RadiansToDegrees(
			FMath::Atan2(FVector2D::DotProduct(FromCorner, SquareAcross), FVector2D::DotProduct(FromCorner, SquareOutward)));
		const FVector2D MappedFromCorner = RsDirection(RsMapCornerAngle(Theta, Map.RopeAngle)) * Distance;
		const FVector2D Mapped2D = ShapeCorner + ShapeOutward * MappedFromCorner.X + ShapeAcross * MappedFromCorner.Y;
		FTransform Result = Local;
		Result.SetLocation(FVector(Mapped2D.X, Mapped2D.Y, Location.Z));
		Result.SetRotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(ShapeAngle - SquareAngle)) * Local.GetRotation());
		return Result;
	}

	const float RsPostInset = 51.f;
	const float RsPadOutset = 16.f;
	const float RsRopeOutset = 16.f;

	FTransform RsPushRopesOut(const FString& Name, FTransform Mapped, float ShapeAngle)
	{
		if (Name.StartsWith(TEXT("BP_Ropes")))
		{
			const FVector2D Out = RsDirection(ShapeAngle) * RsRopeOutset;
			Mapped.AddToTranslation(FVector(Out.X, Out.Y, 0.f));
		}
		return Mapped;
	}

	const float RsStepAngles[2] = { 135.f, 315.f };

	float RsSteelStepAngle(const FRsShapeMap& Map, int32 Which)
	{
		const float* Angles = Map.ShapeCorners;
		int32 Best = 0;
		float BestDistance = 1000.f;
		for (int32 Index = 0; Index < Map.Sides; ++Index)
		{
			const float Distance = FMath::Abs(RsDeltaDegrees(Angles[Index], RsStepAngles[Which]));
			if (Distance < BestDistance)
			{
				Best = Index;
				BestDistance = Distance;
			}
		}
		return Angles[Best];
	}

	TArray<float> RsSteelStepAngles(const FRsShapeMap& Map)
	{
		TArray<float> Angles;
		if (Map.Sides == RsTriangleSides)
		{
			for (int32 Index = 0; Index < RsTriangleSides; ++Index)
			{
				Angles.Add(Map.ShapeCorners[Index]);
			}
			return Angles;
		}
		Angles.Add(RsSteelStepAngle(Map, 0));
		Angles.AddUnique(RsSteelStepAngle(Map, 1));
		return Angles;
	}

	FTransform RsMapSteelStep(const FRsShapeMap& Map, const FTransform& Local, float SquareAngle, float ShapeAngle)
	{
		if (Map.Sides != RsTriangleSides)
		{
			return RsMapCornerPart(Map, Local, SquareAngle, ShapeAngle);
		}
		const FVector Location = Local.GetLocation();
		const float FromCentre = (Map.ShapeRopes + RsRopeToMatEdge) / Map.CosHalfStep + RsStepBeyondMat;
		const FVector2D Mapped2D = RsDirection(ShapeAngle) * FromCentre;
		FTransform Result = Local;
		Result.SetLocation(FVector(Mapped2D.X, Mapped2D.Y, Location.Z));
		Result.SetRotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(ShapeAngle - SquareAngle)) * Local.GetRotation());
		return Result;
	}

	bool RsIsPostLike(const FString& Name)
	{
		return Name.StartsWith(TEXT("Cornerpost")) || Name.StartsWith(TEXT("Post_"));
	}

	FTransform RsMapCornerFor(const FString& Name, const FRsShapeMap& Map, const FTransform& Local, float SquareAngle, float ShapeAngle)
	{
		if (Name.StartsWith(TEXT("SteelStep")))
		{
			return RsMapSteelStep(Map, Local, SquareAngle, ShapeAngle);
		}
		float OutwardShift = 0.f;
		if (RsIsPostLike(Name))
		{
			OutwardShift = -RsPostInset;
		}
		else if (Name.StartsWith(TEXT("Turnbuckle_Cover")))
		{
			OutwardShift = RsPadOutset;
		}
		FTransform Shifted = Local;
		const FVector2D Outward = RsDirection(SquareAngle);
		Shifted.AddToTranslation(FVector(Outward.X * OutwardShift, Outward.Y * OutwardShift, 0.f));
		return RsMapCornerPart(Map, Shifted, SquareAngle, ShapeAngle);
	}

	int32 RsTangentAxis(const FQuat& Rotation, float ShapeAngle)
	{
		const FVector2D Tangent(-RsDirection(ShapeAngle).Y, RsDirection(ShapeAngle).X);
		const FVector AxisX = Rotation.GetAxisX();
		const FVector AxisY = Rotation.GetAxisY();
		const FVector AxisZ = Rotation.GetAxisZ();
		const float AlongX = FMath::Abs(AxisX.X * Tangent.X + AxisX.Y * Tangent.Y);
		const float AlongY = FMath::Abs(AxisY.X * Tangent.X + AxisY.Y * Tangent.Y);
		const float AlongZ = FMath::Abs(AxisZ.X * Tangent.X + AxisZ.Y * Tangent.Y);
		return AlongX >= AlongY && AlongX >= AlongZ ? 0 : (AlongY >= AlongZ ? 1 : 2);
	}

	UWorld* RsEditorWorld()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World || (GEditor && GEditor->PlayWorld))
		{
			return nullptr;
		}
		return World;
	}

	AActor* RsFindRing(UWorld* World)
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->GetClass()->GetName() == RsRingClassName && !It->IsChildActor())
			{
				return *It;
			}
		}
		return nullptr;
	}

	bool RsIsRingClass(const UClass* Class)
	{
		for (; Class; Class = Class->GetSuperClass())
		{
			if (Class->GetName() == RsRingClassName)
			{
				return true;
			}
		}
		return false;
	}

	const FName RsRingSetTag(TEXT("AEWRingSet"));
	const FName RsEditingTag(TEXT("AEWRingEditing"));
	const FName RsArenaNoRingTag(TEXT("AEWArenaNoRing"));
	const TCHAR* RsVariantPrefix = TEXT("AEWRingVariant=");

	int32 RsRingVariant(const AActor* Ring)
	{
		for (const FName& Tag : Ring->Tags)
		{
			const FString Text = Tag.ToString();
			if (Text.StartsWith(RsVariantPrefix))
			{
				return FCString::Atoi(*Text.Mid(FCString::Strlen(RsVariantPrefix)));
			}
		}
		return 0;
	}

	TArray<AActor*> RsAllRingActors(UWorld* World)
	{
		TArray<AActor*> Out;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (RsIsRingClass(It->GetClass()) && !It->IsChildActor())
			{
				if (It->Tags.Contains(FName(TEXT("AEWRing2"))))
				{
					Out.Add(*It);
				}
				else
				{
					Out.Insert(*It, 0);
				}
			}
		}
		return Out;
	}

	TArray<AActor*> RsRingSet(UWorld* World)
	{
		TArray<AActor*> Set;
		for (AActor* Ring : RsAllRingActors(World))
		{
			if (Ring->Tags.Contains(RsRingSetTag) && !Ring->IsPendingKill())
			{
				Set.Add(Ring);
			}
		}
		Set.Sort([](const AActor& A, const AActor& B) { return RsRingVariant(&A) < RsRingVariant(&B); });
		return Set;
	}

	AActor* RsEditingRing(UWorld* World)
	{
		TArray<AActor*> Set = RsRingSet(World);
		for (AActor* Ring : Set)
		{
			if (Ring->Tags.Contains(RsEditingTag))
			{
				return Ring;
			}
		}
		return Set.Num() > 0 ? Set[0] : nullptr;
	}

	TArray<AActor*> RsAllRings(UWorld* World)
	{
		if (AActor* Editing = RsEditingRing(World))
		{
			return { Editing };
		}
		return RsAllRingActors(World);
	}

	AActor* RsFindRingByName(UWorld* World, FName Name)
	{
		for (AActor* Ring : RsAllRingActors(World))
		{
			if (Ring && !Ring->IsPendingKill() && Ring->GetFName() == Name)
			{
				return Ring;
			}
		}
		return nullptr;
	}

	TArray<FName> RsRingNames(UWorld* World)
	{
		TArray<FName> Names;
		for (AActor* Ring : RsAllRings(World))
		{
			Names.Add(Ring->GetFName());
		}
		return Names;
	}

	FString* RsReportSink = nullptr;

	void RsReport(const FString& Message)
	{
		UE_LOG(LogAEWRingType, Log, TEXT("%s"), *Message.Replace(TEXT("\n"), TEXT(" ")));
		if (RsReportSink)
		{
			*RsReportSink += Message + TEXT("\n\n");
			return;
		}
		const FText Title = LOCTEXT("Title", "Ring Type");
		FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(Message), &Title);
	}

	bool RsIsSkippedPart(const FString& Name)
	{
		static const TCHAR* SkippedPrefixes[] = { TEXT("SM_Rope_BarbedWire"), TEXT("M_Rope_BarbedWire"), TEXT("Arrow"), TEXT("ELHold"),
			TEXT("BP_StageCollision"), TEXT("Corner_Joint"), TEXT("BP_Ring_Mat"), TEXT("RingGroundDynamicOverlapCheck") };
		for (const TCHAR* Prefix : SkippedPrefixes)
		{
			if (Name.StartsWith(Prefix))
			{
				return true;
			}
		}
		return false;
	}

	FString RsSkippedAncestorName(AActor* Ring, USceneComponent* Component)
	{
		for (USceneComponent* Current = Component; Current && Current != Ring->GetRootComponent() && Current->GetOwner() == Ring;
			Current = Current->GetAttachParent())
		{
			const bool bGroupingArrow = Current != Component && Current->GetName().StartsWith(TEXT("Arrow"));
			if (!bGroupingArrow && RsIsSkippedPart(Current->GetName()))
			{
				return Current->GetName();
			}
		}
		return FString();
	}

	bool RsIsNeverCloned(const FString& Name)
	{
		return Name.StartsWith(TEXT("TagTouchArea")) || Name.StartsWith(TEXT("SteelStep"));
	}

	FString RsClonePrefix(const FString& Name)
	{
		static const TCHAR* DirectionTokens[] = { TEXT("Up"), TEXT("Down"), TEXT("Left"), TEXT("Right"), TEXT("U"), TEXT("D"), TEXT("L"),
			TEXT("R"), TEXT("N"), TEXT("E"), TEXT("S"), TEXT("W"), TEXT("UL"), TEXT("UR"), TEXT("DL"), TEXT("DR") };
		FString Prefix = Name;
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			int32 Underscore;
			if (!Prefix.FindLastChar(TEXT('_'), Underscore))
			{
				break;
			}
			const FString Tail = Prefix.Mid(Underscore + 1);
			bool bDirectionTail = Tail.IsNumeric();
			for (const TCHAR* Token : DirectionTokens)
			{
				bDirectionTail |= Tail.Equals(Token, ESearchCase::CaseSensitive);
			}
			if (!bDirectionTail)
			{
				break;
			}
			Prefix = Prefix.Left(Underscore);
		}
		while (Prefix.Len() > 1 && FChar::IsDigit(Prefix[Prefix.Len() - 1]))
		{
			Prefix = Prefix.LeftChop(1);
		}
		return Prefix;
	}

	FString RsTransformToTag(const FTransform& Transform)
	{
		const FVector Location = Transform.GetLocation();
		const FQuat Rotation = Transform.GetRotation();
		const FVector Scale = Transform.GetScale3D();
		return FString::Printf(TEXT("%f,%f,%f,%f,%f,%f,%f,%f,%f,%f"), Location.X, Location.Y, Location.Z, Rotation.X, Rotation.Y,
			Rotation.Z, Rotation.W, Scale.X, Scale.Y, Scale.Z);
	}

	bool RsTagToTransform(const FString& Text, FTransform& Out, TArray<float>& Extra)
	{
		TArray<FString> Parts;
		Text.ParseIntoArray(Parts, TEXT(","));
		if (Parts.Num() < 10)
		{
			return false;
		}
		TArray<float> Values;
		for (const FString& Part : Parts)
		{
			Values.Add(FCString::Atof(*Part));
		}
		Out = FTransform(FQuat(Values[3], Values[4], Values[5], Values[6]), FVector(Values[0], Values[1], Values[2]),
			FVector(Values[7], Values[8], Values[9]));
		for (int32 Index = 10; Index < Values.Num(); ++Index)
		{
			Extra.Add(Values[Index]);
		}
		return true;
	}

	void RsRememberOriginal(USceneComponent* Component)
	{
		for (const FName& ExistingTag : Component->ComponentTags)
		{
			if (ExistingTag.ToString().StartsWith(RsOrigPrefix))
			{
				return;
			}
		}
		FString Tag = FString(RsOrigPrefix) + RsTransformToTag(Component->GetRelativeTransform());
		if (const UBoxComponent* Box = Cast<UBoxComponent>(Component))
		{
			const FVector Extent = Box->GetUnscaledBoxExtent();
			Tag += FString::Printf(TEXT(",%f,%f,%f"), Extent.X, Extent.Y, Extent.Z);
		}
		Component->ComponentTags.Add(FName(*Tag));
	}

	void RsCopyCollision(const UPrimitiveComponent* Source, UPrimitiveComponent* Target)
	{
		Target->SetCollisionProfileName(Source->GetCollisionProfileName(), false);
		Target->SetCollisionObjectType(Source->GetCollisionObjectType());
		Target->SetCollisionResponseToChannels(Source->GetCollisionResponseToChannels());
		Target->SetCollisionEnabled(Source->GetCollisionEnabled());
		Target->SetGenerateOverlapEvents(Source->GetGenerateOverlapEvents());
	}

	void RsCopyComponentSettings(UActorComponent* Source, UActorComponent* Target)
	{
		static const FName SkippedProperties[] = {
			TEXT("AttachParent"), TEXT("AttachSocketName"), TEXT("AttachChildren"), TEXT("ClientAttachedChildren"),
			TEXT("RelativeLocation"), TEXT("RelativeRotation"), TEXT("RelativeScale3D"), TEXT("BodyInstance"),
			TEXT("ChildActor"), TEXT("ChildActorTemplate"), TEXT("ChildActorName"), TEXT("CreationMethod"),
			TEXT("UCSSerializationIndex"), TEXT("ComponentTags"), TEXT("AssetUserData")
		};
		for (TFieldIterator<FProperty> It(Source->GetClass()); It; ++It)
		{
			FProperty* Property = *It;
			if (Property->HasAnyPropertyFlags(CPF_Transient | CPF_DuplicateTransient | CPF_NonPIEDuplicateTransient | CPF_Deprecated))
			{
				continue;
			}
			bool bSkip = false;
			for (const FName& SkippedName : SkippedProperties)
			{
				bSkip |= Property->GetFName() == SkippedName;
			}
			if (bSkip || !Target->GetClass()->IsChildOf(Property->GetOwnerClass()))
			{
				continue;
			}
			Property->CopyCompleteValue_InContainer(Target, Source);
		}
		for (const FName& Tag : Source->ComponentTags)
		{
			if (!Tag.ToString().StartsWith(TEXT("AEWShape")))
			{
				Target->ComponentTags.Add(Tag);
			}
		}
		const UPrimitiveComponent* SourcePrimitive = Cast<UPrimitiveComponent>(Source);
		UPrimitiveComponent* TargetPrimitive = Cast<UPrimitiveComponent>(Target);
		if (SourcePrimitive && TargetPrimitive)
		{
			RsCopyCollision(SourcePrimitive, TargetPrimitive);
		}
	}

	USceneComponent* RsAddInstanceComponent(
		AActor* Ring, UClass* Class, const FString& WantedName, USceneComponent* Parent, const FTransform& RingLocal)
	{
		FName Name(*WantedName);
		int32 Suffix = 2;
		while (FindObjectFast<UObject>(Ring, Name))
		{
			Name = FName(*FString::Printf(TEXT("%s_%d"), *WantedName, Suffix++));
		}
		USceneComponent* Component = NewObject<USceneComponent>(Ring, Class, Name, RF_Transactional);
		Component->CreationMethod = EComponentCreationMethod::Instance;
		Component->ComponentTags.Add(RsPartTag);
		const FTransform WorldTransform = RingLocal * Ring->GetActorTransform();
		const FTransform ParentTransform = Parent ? Parent->GetComponentTransform() : Ring->GetActorTransform();
		Component->SetupAttachment(Parent ? Parent : Ring->GetRootComponent());
		Component->SetRelativeTransform(WorldTransform.GetRelativeTransform(ParentTransform));
		return Component;
	}

	void RsFinishInstanceComponent(AActor* Ring, USceneComponent* Component)
	{
		Ring->AddInstanceComponent(Component);
		Component->OnComponentCreated();
		Component->RegisterComponent();
	}

	void RsApplyTangentScale(USceneComponent* Component, const FTransform& Mapped, float ShapeAngle, float TangentScale)
	{
		if (FMath::IsNearlyEqual(TangentScale, 1.f))
		{
			return;
		}
		if (UBoxComponent* Box = Cast<UBoxComponent>(Component))
		{
			FVector Extent = Box->GetUnscaledBoxExtent();
			Extent[RsTangentAxis(Mapped.GetRotation(), ShapeAngle)] *= TangentScale;
			Box->SetBoxExtent(Extent, false);
		}
		else if (Component->GetName().StartsWith(TEXT("BP_Apron")))
		{
			FVector Scale = Component->GetRelativeScale3D();
			Scale[RsTangentAxis(Mapped.GetRotation(), ShapeAngle)] *= TangentScale;
			Component->SetRelativeScale3D(Scale);
		}
	}

	void RsSetRingLocalTransform(AActor* Ring, USceneComponent* Component, const FTransform& RingLocal)
	{
		const FTransform WorldTransform = RingLocal * Ring->GetActorTransform();
		USceneComponent* Parent = Component->GetAttachParent();
		const FTransform ParentTransform = Parent ? Parent->GetComponentTransform() : Ring->GetActorTransform();
		const FVector KeepScale = Component->GetRelativeScale3D();
		FTransform Relative = WorldTransform.GetRelativeTransform(ParentTransform);
		Relative.SetScale3D(KeepScale);
		Component->SetRelativeTransform(Relative);
	}

	struct FRsSquareMat
	{
		UMeshComponent* Mesh = nullptr;
		float TopZ = 0.f;
		float BottomZ = 0.f;
		float HalfWidth = 0.f;
		bool bUvFitted = false;
		FVector UFromXY = FVector(0.f, 0.f, 0.5f);
		FVector VFromXY = FVector(0.f, 0.f, 0.5f);
	};

	bool RsSolve3x3(double Matrix[3][3], double Constants[3], double Solution[3])
	{
		const double Determinant = Matrix[0][0] * (Matrix[1][1] * Matrix[2][2] - Matrix[1][2] * Matrix[2][1])
			- Matrix[0][1] * (Matrix[1][0] * Matrix[2][2] - Matrix[1][2] * Matrix[2][0])
			+ Matrix[0][2] * (Matrix[1][0] * Matrix[2][1] - Matrix[1][1] * Matrix[2][0]);
		if (FMath::Abs(Determinant) < 1e-9)
		{
			return false;
		}
		for (int32 Column = 0; Column < 3; ++Column)
		{
			double Replaced[3][3];
			FMemory::Memcpy(Replaced, Matrix, sizeof(Replaced));
			for (int32 Row = 0; Row < 3; ++Row)
			{
				Replaced[Row][Column] = Constants[Row];
			}
			Solution[Column] = (Replaced[0][0] * (Replaced[1][1] * Replaced[2][2] - Replaced[1][2] * Replaced[2][1])
				- Replaced[0][1] * (Replaced[1][0] * Replaced[2][2] - Replaced[1][2] * Replaced[2][0])
					+ Replaced[0][2] * (Replaced[1][0] * Replaced[2][1] - Replaced[1][1] * Replaced[2][0]))
				/ Determinant;
		}
		return true;
	}

	bool RsReadSquareMat(AActor* Ring, FRsSquareMat& Out, FString& Note)
	{
		UChildActorComponent* MatComp = nullptr;
		TInlineComponentArray<UChildActorComponent*> ChildActors(Ring);
		for (UChildActorComponent* Child : ChildActors)
		{
			if (Child->GetName().StartsWith(TEXT("BP_Ring_Mat")))
			{
				MatComp = Child;
			}
		}
		AActor* MatActor = MatComp ? MatComp->GetChildActor() : nullptr;
		if (!MatActor)
		{
			Note = TEXT("the square mat actor was not found");
			return false;
		}
		TInlineComponentArray<UMeshComponent*> Meshes(MatActor);
		float BestArea = 0.f;
		for (UMeshComponent* MeshComponent : Meshes)
		{
			const UStaticMeshComponent* StaticComponent = Cast<UStaticMeshComponent>(MeshComponent);
			const USkinnedMeshComponent* SkinnedComponent = Cast<USkinnedMeshComponent>(MeshComponent);
			const bool bHasMesh = (StaticComponent && StaticComponent->GetStaticMesh()) || (SkinnedComponent && SkinnedComponent->SkeletalMesh);
			if (!bHasMesh)
			{
				continue;
			}
			const FBox MeshBounds = MeshComponent->Bounds.GetBox();
			const float Area = MeshBounds.GetSize().X * MeshBounds.GetSize().Y;
			if (Area > BestArea)
			{
				BestArea = Area;
				Out.Mesh = MeshComponent;
			}
		}
		if (!Out.Mesh)
		{
			Note = TEXT("the square mat has no mesh");
			return false;
		}
		const FTransform RingTransform = Ring->GetActorTransform();
		FBox WorldBounds = Out.Mesh->Bounds.GetBox();
		if (const USkinnedMeshComponent* Skinned = Cast<USkinnedMeshComponent>(Out.Mesh))
		{
			if (Skinned->SkeletalMesh)
			{
				WorldBounds = Skinned->SkeletalMesh->GetImportedBounds().GetBox().TransformBy(Skinned->GetComponentTransform());
			}
		}
		const FVector LocalMin = RingTransform.InverseTransformPosition(WorldBounds.Min);
		const FVector LocalMax = RingTransform.InverseTransformPosition(WorldBounds.Max);
		Out.TopZ = FMath::Max(LocalMin.Z, LocalMax.Z);
		Out.BottomZ = FMath::Min(LocalMin.Z, LocalMax.Z);
		Out.HalfWidth = FMath::Min(
			FMath::Max(FMath::Abs(LocalMin.X), FMath::Abs(LocalMax.X)), FMath::Max(FMath::Abs(LocalMin.Y), FMath::Abs(LocalMax.Y)));
		const UStaticMeshComponent* StaticMat = Cast<UStaticMeshComponent>(Out.Mesh);
		if (!StaticMat)
		{
			Note = TEXT("skeletal mat - plain mapping used");
			return true;
		}
		UStaticMesh* Mesh = StaticMat->GetStaticMesh();
		const FStaticMeshRenderData* RenderData = Mesh->GetRenderData();
		if (!RenderData || RenderData->LODResources.Num() == 0)
		{
			Note = TEXT("mat UVs not readable (no render data) - plain mapping used");
			return true;
		}
		const FStaticMeshLODResources& LOD = RenderData->LODResources[0];
		const FPositionVertexBuffer& Positions = LOD.VertexBuffers.PositionVertexBuffer;
		const FStaticMeshVertexBuffer& Vertices = LOD.VertexBuffers.StaticMeshVertexBuffer;
		if (Positions.GetNumVertices() == 0 || !const_cast<FPositionVertexBuffer&>(Positions).GetVertexData()
			|| !const_cast<FStaticMeshVertexBuffer&>(Vertices).GetTexCoordData()
			|| !const_cast<FStaticMeshVertexBuffer&>(Vertices).GetTangentData())
		{
			Note = TEXT("mat UVs not readable (cooked mesh without CPU data) - plain mapping used");
			return true;
		}
		const FTransform MeshTransform = Out.Mesh->GetComponentTransform();
		TArray<FVector> TopPoints;
		TArray<FVector2D> TopUVs;
		float MaxZ = -FLT_MAX;
		for (uint32 Index = 0; Index < Positions.GetNumVertices(); ++Index)
		{
			const FVector Normal = MeshTransform.TransformVectorNoScale(FVector(Vertices.VertexTangentZ(Index)));
			if (Normal.Z < 0.9f)
			{
				continue;
			}
			const FVector Local = RingTransform.InverseTransformPosition(MeshTransform.TransformPosition(Positions.VertexPosition(Index)));
			TopPoints.Add(Local);
			TopUVs.Add(Vertices.GetVertexUV(Index, 0));
			MaxZ = FMath::Max(MaxZ, Local.Z);
		}
		double NormalMatrix[3][3] = {}, ConstantsU[3] = {}, ConstantsV[3] = {};
		int32 UsedCount = 0;
		for (int32 Index = 0; Index < TopPoints.Num(); ++Index)
		{
			if (TopPoints[Index].Z < MaxZ - 1.f)
			{
				continue;
			}
			const double Row[3] = { TopPoints[Index].X, TopPoints[Index].Y, 1.0 };
			for (int32 RowIndex = 0; RowIndex < 3; ++RowIndex)
			{
				for (int32 ColumnIndex = 0; ColumnIndex < 3; ++ColumnIndex)
				{
					NormalMatrix[RowIndex][ColumnIndex] += Row[RowIndex] * Row[ColumnIndex];
				}
				ConstantsU[RowIndex] += Row[RowIndex] * TopUVs[Index].X;
				ConstantsV[RowIndex] += Row[RowIndex] * TopUVs[Index].Y;
			}
			++UsedCount;
		}
		double SolutionU[3], SolutionV[3];
		if (UsedCount >= 3 && RsSolve3x3(NormalMatrix, ConstantsU, SolutionU) && RsSolve3x3(NormalMatrix, ConstantsV, SolutionV))
		{
			Out.TopZ = MaxZ;
			Out.UFromXY = FVector(SolutionU[0], SolutionU[1], SolutionU[2]);
			Out.VFromXY = FVector(SolutionV[0], SolutionV[1], SolutionV[2]);
			Out.bUvFitted = true;
			Note = FString::Printf(TEXT("mat UVs fitted from %d top vertices (logo centre uv %.3f %.3f)"), UsedCount, (float)SolutionU[2],
				(float)SolutionV[2]);
		}
		else
		{
			Note = TEXT("mat UV fit failed - plain mapping used");
		}
		return true;
	}

	void RsClipPolygon(TArray<FVector>& Polygon, int32 Axis, float Low, float High)
	{
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			const float Sign = Pass == 0 ? 1.f : -1.f;
			const float Limit = Pass == 0 ? Low : High;
			TArray<FVector> Kept;
			for (int32 Index = 0; Index < Polygon.Num(); ++Index)
			{
				const FVector Current = Polygon[Index];
				const FVector Next = Polygon[(Index + 1) % Polygon.Num()];
				const float CurrentInside = (Current[Axis] - Limit) * Sign;
				const float NextInside = (Next[Axis] - Limit) * Sign;
				if (CurrentInside >= 0.f)
				{
					Kept.Add(Current);
				}
				if ((CurrentInside >= 0.f) != (NextInside >= 0.f))
				{
					Kept.Add(Current + (Next - Current) * (CurrentInside / (CurrentInside - NextInside)));
				}
			}
			Polygon = Kept;
		}
	}

	UStaticMesh* RsBuildShapeMatMesh(
		const FString& Folder, const FString& ArenaName, const FRsShapeMap& Map, const FRsSquareMat& MatSource, FString& OutPath)
	{
		const FString Name = TEXT("SM_RingTypeMat_") + ArenaName;
		const FString PackageName = Folder / TEXT("RingType") / Name;
		UPackage* Package = CreatePackage(*PackageName);
		UStaticMesh* Mesh = FindObject<UStaticMesh>(Package, *Name);
		if (!Mesh)
		{
			Mesh = NewObject<UStaticMesh>(Package, FName(*Name), RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Mesh);
		}
		Mesh->Modify();
		const float InnerDistance = MatSource.HalfWidth + (Map.ShapeRopes - Map.SquareRopes);
		const float CornerDistance = InnerDistance / Map.CosHalfStep;
		const float MatTop = MatSource.TopZ;
		const float MatBottom = FMath::Clamp(MatSource.BottomZ, MatTop - 60.f, MatTop - 5.f);
		const float TextureEdge = Map.Sides == RsTriangleSides ? MatSource.HalfWidth : 100000.f;
		auto UvAt = [&MatSource, TextureEdge](const FVector& Vertex)
		{
			const FVector Point(FMath::Clamp(Vertex.X, -TextureEdge, TextureEdge), FMath::Clamp(Vertex.Y, -TextureEdge, TextureEdge), Vertex.Z);
			if (MatSource.bUvFitted)
			{
				return FVector2D(MatSource.UFromXY.X * Point.X + MatSource.UFromXY.Y * Point.Y + MatSource.UFromXY.Z,
					MatSource.VFromXY.X * Point.X + MatSource.VFromXY.Y * Point.Y + MatSource.VFromXY.Z);
			}
			return FVector2D(0.5f + Point.X / (2.f * MatSource.HalfWidth), 0.5f + Point.Y / (2.f * MatSource.HalfWidth));
		};

		FMeshDescription Description;
		FStaticMeshAttributes Attributes(Description);
		Attributes.Register();
		TVertexAttributesRef<FVector> Positions = Attributes.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector2D> Uvs = Attributes.GetVertexInstanceUVs();
		TVertexInstanceAttributesRef<FVector> Normals = Attributes.GetVertexInstanceNormals();
		TPolygonGroupAttributesRef<FName> SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();
		Uvs.SetNumIndices(1);
		const FPolygonGroupID TopGroup = Description.CreatePolygonGroup();
		SlotNames[TopGroup] = TEXT("Mat");
		const FPolygonGroupID SideGroup = Description.CreatePolygonGroup();
		SlotNames[SideGroup] = TEXT("Skirt");

		auto AddTriangle = [&](FPolygonGroupID Group, const FVector& First, const FVector& Second, const FVector& Third,
			const FVector& Normal, bool bPlanarUV)
		{
			const FVector Points[3] = { First, Second, Third };
			for (int32 Winding = 0; Winding < 2; ++Winding)
			{
				TArray<FVertexInstanceID> InstanceIds;
				for (int32 Index = 0; Index < 3; ++Index)
				{
					const FVector& Vertex = Points[Winding == 0 ? Index : 2 - Index];
					const FVertexID VertexId = Description.CreateVertex();
					Positions[VertexId] = Vertex;
					const FVertexInstanceID Instance = Description.CreateVertexInstance(VertexId);
					Normals[Instance] = Winding == 0 ? Normal : -Normal;
					Uvs.Set(Instance, 0, bPlanarUV ? UvAt(Vertex) : FVector2D((Vertex.X + Vertex.Y) / 200.f, Vertex.Z / 100.f));
					InstanceIds.Add(Instance);
				}
				Description.CreatePolygon(Group, InstanceIds);
			}
		};

		const int32 NumCorners = Map.Sides;
		FVector Corners[8];
		for (int32 CornerIndex = 0; CornerIndex < NumCorners; ++CornerIndex)
		{
			const FVector2D Direction = RsDirection(Map.ShapeCorners[CornerIndex]);
			Corners[CornerIndex] = FVector(Direction.X * CornerDistance, Direction.Y * CornerDistance, MatTop);
		}
		const FVector Centre(0.f, 0.f, MatTop);
		auto AddTopTiles = [&](const FVector& First, const FVector& Second, const FVector& Third)
		{
			const float Edges[4] = { -100000.f, -TextureEdge, TextureEdge, 100000.f };
			for (int32 Tile = 0; Tile < 9; ++Tile)
			{
				TArray<FVector> Polygon = { First, Second, Third };
				RsClipPolygon(Polygon, 0, Edges[Tile % 3], Edges[Tile % 3 + 1]);
				RsClipPolygon(Polygon, 1, Edges[Tile / 3], Edges[Tile / 3 + 1]);
				for (int32 Index = 2; Index < Polygon.Num(); ++Index)
				{
					const FVector Across = FVector::CrossProduct(Polygon[Index - 1] - Polygon[0], Polygon[Index] - Polygon[0]);
					if (Across.Size() > 0.1f)
					{
						AddTriangle(TopGroup, Polygon[0], Polygon[Index - 1], Polygon[Index], FVector::UpVector, true);
					}
				}
			}
		};
		for (int32 CornerIndex = 0; CornerIndex < NumCorners; ++CornerIndex)
		{
			if (NumCorners == RsTriangleSides)
			{
				AddTopTiles(Centre, Corners[(CornerIndex + 1) % NumCorners], Corners[CornerIndex]);
			}
			else
			{
				AddTriangle(TopGroup, Centre, Corners[(CornerIndex + 1) % NumCorners], Corners[CornerIndex], FVector::UpVector, true);
			}
			const FVector CornerA = Corners[CornerIndex];
			const FVector CornerB = Corners[(CornerIndex + 1) % NumCorners];
			const FVector CornerABottom(CornerA.X, CornerA.Y, MatBottom);
			const FVector CornerBBottom(CornerB.X, CornerB.Y, MatBottom);
			const FVector2D SideDirection = RsDirection(Map.ShapeSides[CornerIndex]);
			const FVector SideNormal(SideDirection.X, SideDirection.Y, 0.f);
			AddTriangle(SideGroup, CornerA, CornerB, CornerBBottom, SideNormal, false);
			AddTriangle(SideGroup, CornerA, CornerBBottom, CornerABottom, SideNormal, false);
		}

		Mesh->GetStaticMaterials().Reset();
		auto AssetOnly = [](UMaterialInterface* Material)
		{
			while (Material && !Material->IsAsset())
			{
				UMaterialInstance* Instance = Cast<UMaterialInstance>(Material);
				Material = Instance ? Instance->Parent : nullptr;
			}
			return Material;
		};
		UMaterialInterface* TopMat = AssetOnly(MatSource.Mesh ? MatSource.Mesh->GetMaterial(0) : nullptr);
		UMaterialInterface* SideMat = AssetOnly(MatSource.Mesh && MatSource.Mesh->GetNumMaterials() > 1 ? MatSource.Mesh->GetMaterial(1) : nullptr);
		SideMat = SideMat ? SideMat : TopMat;
		Mesh->GetStaticMaterials().Add(FStaticMaterial(TopMat, TEXT("Mat"), TEXT("Mat")));
		Mesh->GetStaticMaterials().Add(FStaticMaterial(SideMat, TEXT("Skirt"), TEXT("Skirt")));
		if (Mesh->GetNumSourceModels() == 0)
		{
			Mesh->AddSourceModel();
		}
		FStaticMeshSourceModel& SourceModel = Mesh->GetSourceModel(0);
		SourceModel.BuildSettings.bRecomputeNormals = false;
		SourceModel.BuildSettings.bRecomputeTangents = true;
		SourceModel.BuildSettings.bGenerateLightmapUVs = true;
		SourceModel.BuildSettings.SrcLightmapIndex = 0;
		SourceModel.BuildSettings.DstLightmapIndex = 1;
		Mesh->SetLightMapCoordinateIndex(1);
		Mesh->CreateMeshDescription(0, MoveTemp(Description));
		Mesh->CommitMeshDescription(0);

		Mesh->CreateBodySetup();
		UBodySetup* Body = Mesh->GetBodySetup();
		Body->Modify();
		Body->RemoveSimpleCollision();
		FKConvexElem Hull;
		for (int32 CornerIndex = 0; CornerIndex < NumCorners; ++CornerIndex)
		{
			Hull.VertexData.Add(Corners[CornerIndex]);
			Hull.VertexData.Add(FVector(Corners[CornerIndex].X, Corners[CornerIndex].Y, MatBottom));
		}
		Hull.UpdateElemBox();
		Body->AggGeom.ConvexElems.Add(Hull);
		Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		Body->InvalidatePhysicsData();
		Body->CreatePhysicsMeshes();
		Mesh->Build(true);
		Mesh->PostEditChange();
		Mesh->MarkPackageDirty();
		OutPath = PackageName;
		return Mesh;
	}

	bool RsNameHasAny(const FString& Name, std::initializer_list<const TCHAR*> Parts)
	{
		for (const TCHAR* Part : Parts)
		{
			if (Name.Contains(Part))
			{
				return true;
			}
		}
		return false;
	}

	const UMaterialInstance* RsNextInstance(const UMaterialInterface*& Current)
	{
		const UMaterialInstance* Instance = Cast<UMaterialInstance>(Current);
		Current = Instance ? Instance->Parent : nullptr;
		return Instance;
	}

	UTexture* RsTextureInChain(const UMaterialInterface* Material, const TCHAR* Name)
	{
		while (const UMaterialInstance* Instance = RsNextInstance(Material))
		{
			for (const FTextureParameterValue& Value : Instance->TextureParameterValues)
			{
				if (Value.ParameterValue && Value.ParameterInfo.Name == FName(Name))
				{
					return Value.ParameterValue;
				}
			}
		}
		return nullptr;
	}

	bool RsColorInChain(const UMaterialInterface* Material, const TCHAR* Name, FLinearColor& Out)
	{
		while (const UMaterialInstance* Instance = RsNextInstance(Material))
		{
			for (const FVectorParameterValue& Value : Instance->VectorParameterValues)
			{
				if (Value.ParameterInfo.Name == FName(Name))
				{
					Out = Value.ParameterValue;
					return true;
				}
			}
		}
		return false;
	}

	float RsScalarInChain(const UMaterialInterface* Material, const TCHAR* Name, float Default)
	{
		while (const UMaterialInstance* Instance = RsNextInstance(Material))
		{
			for (const FScalarParameterValue& Value : Instance->ScalarParameterValues)
			{
				if (Value.ParameterInfo.Name == FName(Name))
				{
					return Value.ParameterValue;
				}
			}
		}
		return Default;
	}

	TArray<FName> RsTextureParameterNames(const UMaterialInterface* Material)
	{
		TArray<FName> Names;
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		Material->GetAllTextureParameterInfo(Infos, Ids);
		for (const FMaterialParameterInfo& Info : Infos)
		{
			Names.AddUnique(Info.Name);
		}
		while (const UMaterialInstance* Instance = RsNextInstance(Material))
		{
			for (const FTextureParameterValue& Value : Instance->TextureParameterValues)
			{
				Names.AddUnique(Value.ParameterInfo.Name);
			}
		}
		return Names;
	}

	bool RsIsCookedAsset(const UObject* Asset)
	{
		return Asset && Asset->GetOutermost()->HasAnyPackageFlags(PKG_FilterEditorOnly);
	}

	int32 RsBlockBytes(EPixelFormat Format)
	{
		switch (Format)
		{
		case PF_DXT1:
		case PF_BC4:
			return 8;
		case PF_DXT3:
		case PF_DXT5:
		case PF_BC5:
		case PF_BC7:
			return 16;
		default:
			return 0;
		}
	}

	TMap<TWeakObjectPtr<UTexture2D>, TWeakObjectPtr<UTexture2D>> RsSharpOf;

	UTexture* RsSharpTexture(UTexture* Texture)
	{
		UTexture2D* Source = Cast<UTexture2D>(Texture);
		if (!RsIsCookedAsset(Source) || !Source->PlatformData)
		{
			return Texture;
		}
		if (const TWeakObjectPtr<UTexture2D>* Known = RsSharpOf.Find(Source))
		{
			if (Known->IsValid())
			{
				return Known->Get();
			}
		}
		const EPixelFormat Format = Source->PlatformData->PixelFormat;
		const int64 BlockBytes = RsBlockBytes(Format);
		TIndirectArray<FTexture2DMipMap>& Mips = Source->PlatformData->Mips;
		if (BlockBytes == 0 || Mips.Num() == 0 || !(Mips[0].BulkData.GetBulkDataFlags() & BULKDATA_PayloadInSeperateFile))
		{
			return Texture;
		}
		const FString BulkFile = FPackageName::LongPackageNameToFilename(Source->GetOutermost()->GetName(), TEXT(".ubulk"));
		TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*BulkFile));
		if (!Reader)
		{
			return Texture;
		}
		UTexture2D* Sharp = nullptr;
		for (int32 Index = 0; Index < Mips.Num(); ++Index)
		{
			const FTexture2DMipMap& Mip = Mips[Index];
			const int64 Size = Mip.BulkData.GetBulkDataSize();
			const int64 Offset = Mip.BulkData.GetBulkDataOffsetInFile();
			const int64 Wanted = static_cast<int64>((Mip.SizeX + 3) / 4) * ((Mip.SizeY + 3) / 4) * BlockBytes;
			if (!(Mip.BulkData.GetBulkDataFlags() & BULKDATA_PayloadInSeperateFile) || Size != Wanted || Offset < 0
				|| Offset + Size > Reader->TotalSize())
			{
				break;
			}
			FTexture2DMipMap* NewMip = nullptr;
			if (!Sharp)
			{
				Sharp = UTexture2D::CreateTransient(Mip.SizeX, Mip.SizeY, Format);
				if (!Sharp)
				{
					return Texture;
				}
				NewMip = &Sharp->PlatformData->Mips[0];
			}
			else
			{
				NewMip = new FTexture2DMipMap();
				Sharp->PlatformData->Mips.Add(NewMip);
				NewMip->SizeX = Mip.SizeX;
				NewMip->SizeY = Mip.SizeY;
			}
			NewMip->BulkData.Lock(LOCK_READ_WRITE);
			void* Data = NewMip->BulkData.Realloc(Size);
			Reader->Seek(Offset);
			Reader->Serialize(Data, Size);
			NewMip->BulkData.Unlock();
		}
		if (!Sharp)
		{
			return Texture;
		}
		Sharp->SRGB = Source->SRGB;
		Sharp->CompressionSettings = Source->CompressionSettings;
		Sharp->Filter = Source->Filter;
		Sharp->AddressX = Source->AddressX;
		Sharp->AddressY = Source->AddressY;
		Sharp->NeverStream = true;
		Sharp->UpdateResource();
		RsSharpOf.Add(Source, Sharp);
		return Sharp;
	}

	UTexture* RsFindColourTexture(UMaterialInterface* Material)
	{
		if (!Material)
		{
			return nullptr;
		}
		if (UTexture* BaseColor = RsTextureInChain(Material, TEXT("Base_Color")))
		{
			return BaseColor;
		}
		TArray<UTexture*> Candidates;
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		Material->GetAllTextureParameterInfo(Infos, Ids);
		for (const FMaterialParameterInfo& Info : Infos)
		{
			UTexture* Texture = nullptr;
			if (Material->GetTextureParameterValue(Info, Texture) && Texture)
			{
				Candidates.Add(Texture);
			}
		}
		TArray<UTexture*> Used;
		Material->GetUsedTextures(Used, EMaterialQualityLevel::Num, true, ERHIFeatureLevel::SM5, true);
		Candidates.Append(Used);
		UTexture* Fallback = nullptr;
		for (UTexture* Texture : Candidates)
		{
			if (!Texture)
			{
				continue;
			}
			const FString Name = Texture->GetName();
			if (RsNameHasAny(Name, { TEXT("_col"), TEXT("_Col"), TEXT("BaseColor"), TEXT("Albedo"), TEXT("Diffuse") }))
			{
				return Texture;
			}
			if (!Fallback && !RsNameHasAny(Name, { TEXT("_n"), TEXT("_N"), TEXT("_orm"), TEXT("_ORM"), TEXT("Normal"), TEXT("Mask") }))
			{
				Fallback = Texture;
			}
		}
		return Fallback;
	}

	UMaterial* RsEnsurePreviewMaterial(const FString& Folder)
	{
		const FString Name = TEXT("M_RingTypePreview");
		const FString PackageName = Folder / TEXT("RingType") / Name;
		UMaterial* Material = LoadObject<UMaterial>(nullptr, *(PackageName + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (Material)
		{
			for (UMaterialExpression* Expression : Material->Expressions)
			{
				UMaterialExpressionScalarParameter* Scalar = Cast<UMaterialExpressionScalarParameter>(Expression);
				if (Scalar && Scalar->ParameterName == FName(TEXT("NormalOn")))
				{
					return Material;
				}
			}
			Material->Modify();
			Material->Expressions.Reset();
		}
		UPackage* Package = Material ? Material->GetOutermost() : CreatePackage(*PackageName);
		if (!Material)
		{
			Material = NewObject<UMaterial>(Package, FName(*Name), RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Material);
		}
		auto Place = [Material](UMaterialExpression* Expression, int32 X, int32 Y)
		{
			Expression->MaterialExpressionEditorX = X;
			Expression->MaterialExpressionEditorY = Y;
			Material->Expressions.Add(Expression);
		};
		UTexture2D* DefaultTexture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
		UTexture2D* DefaultNormal = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineMaterials/DefaultNormal.DefaultNormal"));
		auto TextureParameter = [&](const TCHAR* ParameterName, UTexture2D* Default, EMaterialSamplerType Sampler, int32 Y)
		{
			UMaterialExpressionTextureSampleParameter2D* Sample = NewObject<UMaterialExpressionTextureSampleParameter2D>(Material);
			Sample->ParameterName = ParameterName;
			Sample->Texture = Default;
			Sample->SamplerType = Sampler;
			Place(Sample, -1400, Y);
			return Sample;
		};
		auto ScalarParameter = [&](const TCHAR* ParameterName, float Default, int32 Y)
		{
			UMaterialExpressionScalarParameter* Scalar = NewObject<UMaterialExpressionScalarParameter>(Material);
			Scalar->ParameterName = ParameterName;
			Scalar->DefaultValue = Default;
			Place(Scalar, -1000, Y);
			return Scalar;
		};
		auto ColorParameter = [&](const TCHAR* ParameterName, int32 Y)
		{
			UMaterialExpressionVectorParameter* Vector = NewObject<UMaterialExpressionVectorParameter>(Material);
			Vector->ParameterName = ParameterName;
			Vector->DefaultValue = FLinearColor::White;
			Place(Vector, -1000, Y);
			return Vector;
		};
		auto Lerp = [&](UMaterialExpression* A, int32 OutputA, UMaterialExpression* ValueB, int32 OutputB, UMaterialExpression* Alpha, int32 X, int32 Y)
		{
			UMaterialExpressionLinearInterpolate* Blend = NewObject<UMaterialExpressionLinearInterpolate>(Material);
			Blend->A.Connect(OutputA, A);
			Blend->B.Connect(OutputB, ValueB);
			Blend->Alpha.Connect(0, Alpha);
			Place(Blend, X, Y);
			return Blend;
		};
		auto Multiply = [&](UMaterialExpression* A, int32 OutputA, UMaterialExpression* ValueB, int32 X, int32 Y)
		{
			UMaterialExpressionMultiply* Product = NewObject<UMaterialExpressionMultiply>(Material);
			Product->A.Connect(OutputA, A);
			Product->B.Connect(0, ValueB);
			Place(Product, X, Y);
			return Product;
		};
		auto Constant = [&](float Value, int32 Y)
		{
			UMaterialExpressionConstant* Fixed = NewObject<UMaterialExpressionConstant>(Material);
			Fixed->R = Value;
			Place(Fixed, -1000, Y);
			return Fixed;
		};
		UMaterialExpression* Base = TextureParameter(TEXT("BaseTexture"), DefaultTexture, SAMPLERTYPE_Color, 0);
		UMaterialExpression* Tinted = Multiply(Base, 0, ColorParameter(TEXT("BaseTint"), 100), -700, 0);
		UMaterialExpression* Coloured = Lerp(
			Tinted, 0, ColorParameter(TEXT("Blend_Color"), 300), 0, ScalarParameter(TEXT("BlendColorAmount"), 0.f, 500), -500, 100);
		UMaterialExpression* Logo = TextureParameter(TEXT("Blend_Texture"), DefaultTexture, SAMPLERTYPE_Color, 600);
		UMaterialExpression* LogoAlpha = Multiply(Logo, 4, ScalarParameter(TEXT("BlendTextureOn"), 0.f, 600), -700, 600);
		Material->BaseColor.Connect(0, Lerp(Coloured, 0, Logo, 0, LogoAlpha, -300, 300));
		UMaterialExpression* Packed = TextureParameter(TEXT("PackedTexture"), DefaultTexture, SAMPLERTYPE_Color, 900);
		UMaterialExpression* PackedOn = ScalarParameter(TEXT("PackedOn"), 0.f, 900);
		Material->AmbientOcclusion.Connect(0, Lerp(Constant(1.f, 1000), 0, Packed, 1, PackedOn, -500, 900));
		Material->Roughness.Connect(0, Lerp(Constant(0.7f, 1100), 0, Packed, 2, PackedOn, -500, 1050));
		Material->Metallic.Connect(0, Lerp(Constant(0.f, 1200), 0, Packed, 3, PackedOn, -500, 1200));
		Material->Specular.Connect(0, ScalarParameter(TEXT("SpecularAmount"), 0.5f, 1300));
		UMaterialExpression* Bumps = TextureParameter(TEXT("NormalTexture"), DefaultNormal, SAMPLERTYPE_Normal, 1500);
		UMaterialExpressionConstant3Vector* Flat = NewObject<UMaterialExpressionConstant3Vector>(Material);
		Flat->Constant = FLinearColor(0.f, 0.f, 1.f);
		Place(Flat, -1000, 1500);
		Material->Normal.Connect(0, Lerp(Flat, 0, Bumps, 0, ScalarParameter(TEXT("NormalOn"), 0.f, 1700), -500, 1500));
		Material->bUsedWithSkeletalMesh = true;
		Material->PostEditChange();
		Material->MarkPackageDirty();
		UEditorLoadingAndSavingUtils::SavePackages({ Package }, false);
		return Material;
	}

	struct FRsPreviewLook
	{
		UTexture* Base = nullptr;
		UTexture* Normal = nullptr;
		UTexture* Packed = nullptr;
		UTexture* Logo = nullptr;
		FLinearColor Tint = FLinearColor::White;
		FLinearColor Color = FLinearColor::White;
		float ColorAmount = 0.f;
		float Specular = 0.5f;
	};

	FRsPreviewLook RsReadGameLook(UMaterialInterface* Material)
	{
		FRsPreviewLook Values;
		Values.Base = RsFindColourTexture(Material);
		Values.Normal = RsTextureInChain(Material, TEXT("Normal"));
		Values.Packed = RsTextureInChain(Material, TEXT("AO/Roughness/Metallic"));
		Values.Logo = RsTextureInChain(Material, TEXT("Blend_Texture"));
		RsColorInChain(Material, TEXT("Blend_Color"), Values.Color);
		Values.ColorAmount = FMath::Clamp(RsScalarInChain(Material, TEXT("Use_Blend_Color"), 0.f), 0.f, 1.f);
		Values.Specular = FMath::Clamp(RsScalarInChain(Material, TEXT("Specular_Value"), 0.5f), 0.f, 1.f);
		if (Values.Base && Values.Base->GetName() == TEXT("T_Dummy_col"))
		{
			RsColorInChain(Material, TEXT("Use_Single_Color"), Values.Tint);
		}
		return Values;
	}

	void RsSetPreviewValue(UMaterialInstanceDynamic* Preview, const TCHAR* Name, UTexture* Value)
	{
		Preview->SetTextureParameterValue(Name, Value);
	}

	void RsSetPreviewValue(UMaterialInstanceDynamic* Preview, const TCHAR* Name, float Value)
	{
		Preview->SetScalarParameterValue(Name, Value);
	}

	void RsSetPreviewValue(UMaterialInstanceDynamic* Preview, const TCHAR* Name, const FLinearColor& Value)
	{
		Preview->SetVectorParameterValue(Name, Value);
	}

	void RsSetPreviewValue(UMaterialInstanceConstant* Preview, const TCHAR* Name, UTexture* Value)
	{
		Preview->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(Name), Value);
	}

	void RsSetPreviewValue(UMaterialInstanceConstant* Preview, const TCHAR* Name, float Value)
	{
		Preview->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(Name), Value);
	}

	void RsSetPreviewValue(UMaterialInstanceConstant* Preview, const TCHAR* Name, const FLinearColor& Value)
	{
		Preview->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(Name), Value);
	}

	template <typename InstanceType>
	void RsFillPreview(InstanceType* Preview, const FRsPreviewLook& Values)
	{
		auto SetOptional = [Preview](const TCHAR* TextureName, const TCHAR* SwitchName, UTexture* Texture)
		{
			if (Texture)
			{
				RsSetPreviewValue(Preview, TextureName, RsSharpTexture(Texture));
			}
			RsSetPreviewValue(Preview, SwitchName, Texture ? 1.f : 0.f);
		};
		if (Values.Base)
		{
			RsSetPreviewValue(Preview, TEXT("BaseTexture"), RsSharpTexture(Values.Base));
		}
		SetOptional(TEXT("Blend_Texture"), TEXT("BlendTextureOn"), Values.Logo);
		SetOptional(TEXT("PackedTexture"), TEXT("PackedOn"), Values.Packed);
		SetOptional(TEXT("NormalTexture"), TEXT("NormalOn"), Values.Normal);
		RsSetPreviewValue(Preview, TEXT("BaseTint"), Values.Tint);
		RsSetPreviewValue(Preview, TEXT("Blend_Color"), Values.Color);
		RsSetPreviewValue(Preview, TEXT("BlendColorAmount"), Values.ColorAmount);
		RsSetPreviewValue(Preview, TEXT("SpecularAmount"), Values.Specular);
	}

	UMaterialInstanceConstant* RsMakePreviewInstance(const FString& Folder, const FString& ArenaName, UMaterialInterface* GameMaterial, FString& OutNote)
	{
		UMaterial* Parent = RsEnsurePreviewMaterial(Folder);
		if (!Parent)
		{
			OutNote = TEXT("preview material could not be made");
			return nullptr;
		}
		const FString Name = TEXT("MI_RingTypePreview_") + ArenaName;
		const FString PackageName = Folder / TEXT("RingType") / Name;
		UPackage* Package = CreatePackage(*PackageName);
		UMaterialInstanceConstant* Instance = FindObject<UMaterialInstanceConstant>(Package, *Name);
		if (!Instance)
		{
			Instance = NewObject<UMaterialInstanceConstant>(Package, FName(*Name), RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Instance);
		}
		Instance->Modify();
		Instance->SetParentEditorOnly(Parent);
		Instance->ClearParameterValuesEditorOnly();
		Instance->PostEditChange();
		Instance->MarkPackageDirty();
		UEditorLoadingAndSavingUtils::SavePackages({ Package }, false);
		const FRsPreviewLook Values = RsReadGameLook(GameMaterial);
		RsFillPreview(Instance, Values);
		OutNote = Values.Base ? FString::Printf(TEXT("editor preview shows %s"), *Values.Base->GetName())
							  : FString(TEXT("editor preview is plain (no colour texture found in the game mat material)"));
		return Instance;
	}

	struct FRsWallRow
	{
		uint8 Type = 0;
		FTransform DefaultTransform;
		FVector Size = FVector::ZeroVector;
	};

	bool RsReadSquareWalls(TArray<FRsWallRow>& Out, FString& Note)
	{
		UDataTable* Table = LoadObject<UDataTable>(nullptr, RsStageCollisionTable);
		if (!Table || !Table->GetRowStruct())
		{
			Note = TEXT("DT_StageCollision not found");
			return false;
		}
		const uint8* Row = Table->FindRowUnchecked(TEXT("Default"));
		if (!Row)
		{
			Note = TEXT("DT_StageCollision has no Default row");
			return false;
		}
		FArrayProperty* ArrayProp = nullptr;
		for (TFieldIterator<FProperty> It(Table->GetRowStruct()); It; ++It)
		{
			if (FArrayProperty* FoundArray = CastField<FArrayProperty>(*It))
			{
				ArrayProp = FoundArray;
				break;
			}
		}
		FStructProperty* WallStructProp = ArrayProp ? CastField<FStructProperty>(ArrayProp->Inner) : nullptr;
		if (!WallStructProp)
		{
			Note = TEXT("DT_StageCollision row has no wall list");
			return false;
		}
		FProperty* TypeProp = nullptr;
		FStructProperty* PosProp = nullptr;
		FStructProperty* SizeProp = nullptr;
		for (TFieldIterator<FProperty> It(WallStructProp->Struct); It; ++It)
		{
			const FString FieldName = It->GetName();
			if (FieldName.StartsWith(TEXT("Type")))
			{
				TypeProp = *It;
			}
			else if (FieldName.StartsWith(TEXT("DefPos")))
			{
				PosProp = CastField<FStructProperty>(*It);
			}
			else if (FieldName.StartsWith(TEXT("Size")))
			{
				SizeProp = CastField<FStructProperty>(*It);
			}
		}
		if (!TypeProp || !PosProp || !SizeProp)
		{
			Note = TEXT("DT_StageCollision wall fields not found");
			return false;
		}
		FScriptArrayHelper Helper(ArrayProp, ArrayProp->ContainerPtrToValuePtr<void>(Row));
		for (int32 Index = 0; Index < Helper.Num(); ++Index)
		{
			const uint8* Element = Helper.GetRawPtr(Index);
			FRsWallRow Wall;
			Wall.Type = *TypeProp->ContainerPtrToValuePtr<uint8>(Element);
			Wall.DefaultTransform = *PosProp->ContainerPtrToValuePtr<FTransform>(Element);
			Wall.Size = *SizeProp->ContainerPtrToValuePtr<FVector>(Element);
			Out.Add(Wall);
		}
		Note = FString::Printf(TEXT("%d square walls read from DT_StageCollision"), Out.Num());
		return true;
	}

	AActor* RsSpawnWall(UWorld* World, ULevel* Level, const FRsWallRow& Wall, const FTransform& WallTransform, float TangentK,
		float ShapeAngle, bool bSide, int32 Index)
	{
		UClass* Class = LoadClass<AActor>(nullptr, Wall.Type == 0 ? RsWallBoxClassPath : RsWallCapsuleClassPath);
		if (!Class)
		{
			return nullptr;
		}
		FActorSpawnParameters Params;
		Params.OverrideLevel = Level;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Actor = World->SpawnActor<AActor>(Class, WallTransform, Params);
		if (!Actor)
		{
			return nullptr;
		}
		Actor->Tags.Add(RsPartTag);
		Actor->SetActorLabel(FString::Printf(TEXT("RingType_Wall_%02d"), Index));
		Actor->SetFolderPath(TEXT("RingType"));
		if (Wall.Type == 0)
		{
			if (UBoxComponent* Box = Actor->FindComponentByClass<UBoxComponent>())
			{
				Box->Modify();
				FVector Extent = Wall.Size;
				if (bSide)
				{
					Extent[RsTangentAxis(WallTransform.GetRotation(), ShapeAngle)] *= TangentK;
				}
				Box->SetBoxExtent(Extent, false);
			}
		}
		else if (UCapsuleComponent* Capsule = Actor->FindComponentByClass<UCapsuleComponent>())
		{
			Capsule->Modify();
			Capsule->SetCapsuleSize(Wall.Size.Y, Wall.Size.X, false);
		}
		Actor->PostEditChange();
		return Actor;
	}

	float RsMeasureSquareRopes(AActor* Ring)
	{
		static const TCHAR* RopeNames[] = { TEXT("BP_Ropes_N"), TEXT("BP_Ropes_E"), TEXT("BP_Ropes_S"), TEXT("BP_Ropes_W") };
		float Sum = 0.f;
		int32 Count = 0;
		TInlineComponentArray<USceneComponent*> Components(Ring);
		for (USceneComponent* Component : Components)
		{
			for (const TCHAR* RopeName : RopeNames)
			{
				if (Component->GetName() == RopeName)
				{
					const FVector Local = Component->GetComponentTransform().GetRelativeTransform(Ring->GetActorTransform()).GetLocation();
					Sum += FMath::Max(FMath::Abs(Local.X), FMath::Abs(Local.Y));
					++Count;
				}
			}
		}
		return Count == 4 && Sum > 400.f ? Sum / Count : 312.f;
	}
}

namespace
{
	const TCHAR* RsLookName = TEXT("BP_RingTypeLook");
	const TCHAR* RsLookClassName = TEXT("BP_RingTypeLook_C");

	struct FRsPart
	{
		const TCHAR* Key;
		const TCHAR* Prefix;
		const TCHAR* Label;
	};

	const FRsPart RsParts[] = {
		{ TEXT("Mat"), TEXT("ShapeMat"), TEXT("Mat") },
		{ TEXT("Apron"), TEXT("BP_Apron"), TEXT("Aprons") },
		{ TEXT("Turnbuckle"), TEXT("Turnbuckle_Cover"), TEXT("Turnbuckle Pads") },
		{ TEXT("Post"), TEXT("Cornerpost"), TEXT("Posts") },
		{ TEXT("Rope"), TEXT("BP_Ropes"), TEXT("Ropes") },
	};

	bool bRsApplying = false;
	FDelegateHandle RsPropertyHandle;
	FDelegateHandle RsMapOpenedHandle;
	FDelegateHandle RsWorldCleanupHandle;
	FDelegateHandle RsPreSaveHandle;
	FDelegateHandle RsTickerHandle;

	void RsAddLookVariable(UBlueprint* Blueprint, const FString& Name, FName Category, UObject* SubCategoryObject, const FString& Group,
		const FString& Tooltip, const FString& DefaultValue = FString())
	{
		if (FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, FName(*Name)) != INDEX_NONE)
		{
			return;
		}
		FEdGraphPinType Type;
		Type.PinCategory = Category;
		Type.PinSubCategoryObject = SubCategoryObject;
		FBlueprintEditorUtils::AddMemberVariable(Blueprint, FName(*Name), Type, DefaultValue);
		FBlueprintEditorUtils::SetBlueprintOnlyEditableFlag(Blueprint, FName(*Name), false);
		FBlueprintEditorUtils::SetBlueprintVariableMetaData(Blueprint, FName(*Name), nullptr, TEXT("tooltip"), Tooltip);
		FBlueprintEditorUtils::SetBlueprintVariableCategory(
			Blueprint, FName(*Name), nullptr, FText::FromString(TEXT("Ring Type|") + Group));
	}

	UClass* RsEnsureLookClass(const FString& Folder)
	{
		const FString PackageName = Folder / TEXT("RingType") / RsLookName;
		UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, *(PackageName + TEXT(".") + RsLookName), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Blueprint)
		{
			UPackage* Package = CreatePackage(*PackageName);
			Blueprint = FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), Package, FName(RsLookName), BPTYPE_Normal,
				UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(), FName(TEXT("AEWArenaTools")));
			if (!Blueprint)
			{
				return nullptr;
			}
			FAssetRegistryModule::AssetCreated(Blueprint);
		}
		const int32 VariablesBefore = Blueprint->NewVariables.Num();
		for (const FRsPart& Part : RsParts)
		{
			const FString PartKey = Part.Key;
			RsAddLookVariable(Blueprint, PartKey + TEXT("Texture"), UEdGraphSchema_K2::PC_Object, UTexture2D::StaticClass(), Part.Label,
				TEXT("Texture to put on this part. A copy of the part's game material is made with this texture swapped in."));
			RsAddLookVariable(Blueprint, PartKey + TEXT("TextureParameter"), UEdGraphSchema_K2::PC_Name, nullptr, Part.Label,
				TEXT("Texture parameter of the game material to replace. Empty = picked for you (the Output Log lists the choices)."));
			RsAddLookVariable(Blueprint, PartKey + TEXT("Material"), UEdGraphSchema_K2::PC_Object, UMaterialInterface::StaticClass(),
				Part.Label, TEXT("Full material for this part. Used instead of the texture when set."));
			RsAddLookVariable(Blueprint, PartKey + TEXT("MaterialSlot"), UEdGraphSchema_K2::PC_Int, nullptr, Part.Label,
				TEXT("Which material slot of the part's first mesh is changed (0 = first)."));
			RsAddLookVariable(Blueprint, PartKey + TEXT("Original"), UEdGraphSchema_K2::PC_Object, UMaterialInterface::StaticClass(),
				Part.Label, TEXT("The part's game material (filled in by the tool; clear it to read it again)."));
			RsAddLookVariable(Blueprint, PartKey + TEXT("Result"), UEdGraphSchema_K2::PC_Object, UMaterialInterface::StaticClass(),
				Part.Label, TEXT("The material the part gets (filled in by the tool; the Essentials mod uses it in game)."));
		}
		{
			const UAEWArenaMakerSettings* ShapeSettings = GetDefault<UAEWArenaMakerSettings>();
			const FString Group = TEXT("In Game Shape");
			const FString Tip = TEXT(" Used by the Essentials mod in this arena when RING TYPE is 6 or 8 sides (other arenas use Essentials.ini).");
			RsAddLookVariable(Blueprint, TEXT("RopeDistance"), UEdGraphSchema_K2::PC_Float, nullptr, Group,
				TEXT("Distance from the ring centre to the ropes, cm (200-500). A 3-sided ring uses Rope Distance (3 sides) from the Arena Maker settings.") + Tip, FString::SanitizeFloat(ShapeSettings->RingTypeRopeDistance));
			RsAddLookVariable(Blueprint, TEXT("Rotation"), UEdGraphSchema_K2::PC_Float, nullptr, Group,
				TEXT("Turns the shape, degrees.") + Tip, FString::SanitizeFloat(ShapeSettings->RingTypeRotation));
			RsAddLookVariable(Blueprint, TEXT("PostInset"), UEdGraphSchema_K2::PC_Float, nullptr, Group,
				TEXT("Pulls the corner posts in, cm.") + Tip, TEXT("51.0"));
			RsAddLookVariable(Blueprint, TEXT("PadOutset"), UEdGraphSchema_K2::PC_Float, nullptr, Group,
				TEXT("Pushes the turnbuckle pads out, cm.") + Tip, TEXT("16.0"));
			RsAddLookVariable(Blueprint, TEXT("RopeOutset"), UEdGraphSchema_K2::PC_Float, nullptr, Group,
				TEXT("Pushes the ropes out, cm.") + Tip, TEXT("16.0"));
			RsAddLookVariable(Blueprint, TEXT("StepAngle1"), UEdGraphSchema_K2::PC_Float, nullptr, Group,
				TEXT("First steel step goes to the corner nearest this angle. A 3-sided ring has one at every corner.") + Tip, TEXT("135.0"));
			RsAddLookVariable(Blueprint, TEXT("StepAngle2"), UEdGraphSchema_K2::PC_Float, nullptr, Group,
				TEXT("Second steel step angle.") + Tip, TEXT("315.0"));
			RsAddLookVariable(Blueprint, TEXT("MatUvTurn"), UEdGraphSchema_K2::PC_Int, nullptr, Group,
				TEXT("Turns the shaped mat's texture: 0, 90, 180 or 270.") + Tip, TEXT("0"));
			RsAddLookVariable(Blueprint, TEXT("RingSides"), UEdGraphSchema_K2::PC_Int, nullptr, TEXT("Preset"),
				TEXT("Which of the arena's rings (3, 4, 6 or 8 sides) this look belongs to; its preset is saved as RSP_<Level>_<RingSides>. ")
				TEXT("Set by the Ring Editor."), TEXT("0"));
			RsAddLookVariable(Blueprint, TEXT("ArenaLevelName"), UEdGraphSchema_K2::PC_String, nullptr, TEXT("Preset"),
				TEXT("The game level this preset is for (e.g. 01_AEW_Dynamite). Empty = this map's name, without _Template for the arena templates."));
		}
		struct FRsPartClassVariable
		{
			const TCHAR* Name;
			const TCHAR* BaseClassPath;
			const TCHAR* Tooltip;
		};
		static const FRsPartClassVariable PartClasses[] = {
			{ TEXT("ApronClass"), TEXT("/Game/GameData/Resources/Models/EmvData/Arean/Common/Apron/0000_Base/BP_Apron.BP_Apron_C"),
				TEXT("Apron used on every side (like Create an Arena's apron). Empty = keep the ring's own.") },
			{ TEXT("RingMatClass"), TEXT("/Game/GameData/Resources/Models/EmvData/Arean/Common/RingMat/0000_Base/BP_RingMat.BP_RingMat_C"),
				TEXT("Ring mat. Empty = keep the ring's own.") },
			{ TEXT("TurnbuckleRow1Class"), TEXT("/Game/GameData/Resources/Models/EmvData/Arean/Common/TB_Cover/0000_Base/BP_TB_Cover.BP_TB_Cover_C"),
				TEXT("Turnbuckle pads Turnbuckle_Cover_1_* (the Output Log lists their height). Empty = keep.") },
			{ TEXT("TurnbuckleRow2Class"), TEXT("/Game/GameData/Resources/Models/EmvData/Arean/Common/TB_Cover/0000_Base/BP_TB_Cover.BP_TB_Cover_C"),
				TEXT("Turnbuckle pads Turnbuckle_Cover_2_*. Empty = keep.") },
			{ TEXT("TurnbuckleRow3Class"), TEXT("/Game/GameData/Resources/Models/EmvData/Arean/Common/TB_Cover/0000_Base/BP_TB_Cover.BP_TB_Cover_C"),
				TEXT("Turnbuckle pads Turnbuckle_Cover_3_*. Empty = keep.") },
			{ TEXT("CornerPostClass"), TEXT("/Game/GameData/Resources/Models/EmvData/Arean/Common/CornerPost/0000_Base/BP_Cornerpost.BP_Cornerpost_C"),
				TEXT("Corner posts. Empty = keep.") },
			{ TEXT("CornerJointClass"), TEXT("/Game/GameData/Resources/Models/EmvData/Arean/Common/CornerJoint/0000_Base/BP_CornerJoint.BP_CornerJoint_C"),
				TEXT("Turnbuckle hardware (corner joint). Empty = keep.") },
		};
		for (const FRsPartClassVariable& Entry : PartClasses)
		{
			UClass* BaseClass = LoadObject<UClass>(nullptr, Entry.BaseClassPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
			RsAddLookVariable(Blueprint, Entry.Name, UEdGraphSchema_K2::PC_Class, BaseClass ? BaseClass : AActor::StaticClass(),
				TEXT("Ring Parts"), Entry.Tooltip);
		}
		UClass* ApronBase = LoadObject<UClass>(nullptr, PartClasses[0].BaseClassPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		UClass* PadBase = LoadObject<UClass>(nullptr, PartClasses[2].BaseClassPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		UClass* PostBase = LoadObject<UClass>(nullptr, PartClasses[5].BaseClassPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		for (int32 Number = 1; Number <= 8; ++Number)
		{
			RsAddLookVariable(Blueprint, FString::Printf(TEXT("ApronSide%dClass"), Number), UEdGraphSchema_K2::PC_Class,
				ApronBase ? ApronBase : AActor::StaticClass(), TEXT("Apron Sides"),
				TEXT("Apron for this side only (beats Apron Class). Side 1 faces the ring's X axis, the rest go clockwise seen from above."));
			const FString CornerGroup = FString::Printf(TEXT("Corner %d"), Number);
			const FString CornerTip = TEXT(" Corner 1 is the first corner clockwise from the ring's X axis, seen from above; ")
				TEXT("The Output Log lists every corner's angle. Beats the all-corners setting.");
			RsAddLookVariable(Blueprint, FString::Printf(TEXT("Corner%dPostClass"), Number), UEdGraphSchema_K2::PC_Class,
				PostBase ? PostBase : AActor::StaticClass(), CornerGroup, TEXT("Corner post for this corner.") + FString(CornerTip));
			for (int32 Row = 1; Row <= 3; ++Row)
			{
				RsAddLookVariable(Blueprint, FString::Printf(TEXT("Corner%dRow%dClass"), Number, Row), UEdGraphSchema_K2::PC_Class,
					PadBase ? PadBase : AActor::StaticClass(), CornerGroup,
					FString::Printf(TEXT("Turnbuckle pad, row %d, for this corner."), Row) + CornerTip);
				RsAddLookVariable(Blueprint, FString::Printf(TEXT("Corner%dRow%dEditMaterial"), Number, Row), UEdGraphSchema_K2::PC_Object,
					UMaterialInterface::StaticClass(), CornerGroup,
					FString::Printf(TEXT("Turnbuckle pad material, row %d, for this corner. Set by the Ring Editor's items."), Row) + CornerTip);
			}
		}
		for (int32 Side = 1; Side <= 8; ++Side)
		{
			const FString Group = TEXT("Apron Sides");
			RsAddLookVariable(Blueprint, FString::Printf(TEXT("ApronSide%dTexture"), Side), UEdGraphSchema_K2::PC_Object,
				UTexture2D::StaticClass(), Group,
				TEXT("Texture for this apron side only (uses Apron Texture Parameter). Side 1 faces the ring's X axis, the rest follow ")
				TEXT("clockwise seen from above; the Output Log lists which apron is which side. Empty = the common apron look."));
			RsAddLookVariable(Blueprint, FString::Printf(TEXT("ApronSide%dMaterial"), Side), UEdGraphSchema_K2::PC_Object,
				UMaterialInterface::StaticClass(), Group, TEXT("Full material for this apron side only. Used instead of its texture when set."));
			RsAddLookVariable(Blueprint, FString::Printf(TEXT("ApronSide%dResult"), Side), UEdGraphSchema_K2::PC_Object,
				UMaterialInterface::StaticClass(), Group,
				TEXT("The material this apron side gets (filled in by the tool; the Essentials mod uses it in game)."));
		}
		UScriptStruct* ColorStruct = TBaseStructure<FLinearColor>::Get();
		const FString NoColor = TEXT("(R=0.000000,G=0.000000,B=0.000000,A=0.000000)");
		const FString ColorTip = TEXT(" Alpha 0 = not set (the arena's own colour stays).");
		auto AddEditSet = [&](const FString& Prefix, const FString& Group, const FString& What)
		{
			RsAddLookVariable(Blueprint, Prefix + TEXT("EditMaterial"), UEdGraphSchema_K2::PC_Object, UMaterialInterface::StaticClass(), Group,
				What + TEXT(": material as Create an Arena sets it (its choices are in GameData/Resources/Models/Create/Env and the DLC ")
					   TEXT("Create/Env folders). Empty = keep."));
			RsAddLookVariable(Blueprint, Prefix + TEXT("BlendColor"), UEdGraphSchema_K2::PC_Struct, ColorStruct, Group,
				What + TEXT(": Create an Arena colour (Blend_Color)." ) + ColorTip, NoColor);
			RsAddLookVariable(Blueprint, Prefix + TEXT("BlendTexture"), UEdGraphSchema_K2::PC_Object, UTexture2D::StaticClass(), Group,
				What + TEXT(": Create an Arena logo / pattern texture (Blend_Texture). Empty = keep."));
		};
		const FString ArenaGroup = TEXT("Create an Arena");
		RsAddLookVariable(Blueprint, TEXT("MatEditMaterial"), UEdGraphSchema_K2::PC_Object, UMaterialInterface::StaticClass(), ArenaGroup,
			TEXT("Ring mat material as Create an Arena sets it (choices in GameData/Resources/Models/Create/Env/01_RingMat). Empty = keep."));
		RsAddLookVariable(Blueprint, TEXT("MatBlendColor"), UEdGraphSchema_K2::PC_Struct, ColorStruct, ArenaGroup,
			TEXT("Ring mat colour (Blend_Color)." ) + ColorTip, NoColor);
		RsAddLookVariable(Blueprint, TEXT("MatLogoTexture"), UEdGraphSchema_K2::PC_Object, UTexture2D::StaticClass(), ArenaGroup,
			TEXT("Ring mat logo (Blend_Texture). Empty = keep."));
		AddEditSet(TEXT("Apron"), ArenaGroup, TEXT("Every apron"));
		for (int32 Row = 1; Row <= 3; ++Row)
		{
			AddEditSet(FString::Printf(TEXT("TurnbuckleRow%d"), Row), ArenaGroup, FString::Printf(TEXT("Turnbuckle pads, row %d"), Row));
		}
		for (int32 Rope = 1; Rope <= 3; ++Rope)
		{
			RsAddLookVariable(Blueprint, FString::Printf(TEXT("Rope%dColor"), Rope), UEdGraphSchema_K2::PC_Struct, ColorStruct, ArenaGroup,
				FString::Printf(TEXT("Colour of rope %d (BP_Rope, BP_Rope1, BP_Rope2 in each rope set) on every side."), Rope) + ColorTip,
				NoColor);
		}
		RsAddLookVariable(Blueprint, TEXT("PostColor"), UEdGraphSchema_K2::PC_Struct, ColorStruct, ArenaGroup,
			TEXT("Colour of every corner post.") + ColorTip, NoColor);
		RsAddLookVariable(Blueprint, TEXT("CornerJointColor"), UEdGraphSchema_K2::PC_Struct, ColorStruct, ArenaGroup,
			TEXT("Colour of the turnbuckle hardware (corner joint).") + ColorTip, NoColor);
		for (int32 Number = 1; Number <= 8; ++Number)
		{
			AddEditSet(FString::Printf(TEXT("ApronSide%d"), Number), TEXT("Apron Sides"), FString::Printf(TEXT("Apron side %d only"), Number));
			RsAddLookVariable(Blueprint, FString::Printf(TEXT("Corner%dPostColor"), Number), UEdGraphSchema_K2::PC_Struct, ColorStruct,
				FString::Printf(TEXT("Corner %d"), Number), TEXT("Colour of this corner's post (beats Post Color).") + ColorTip, NoColor);
		}
		{
			const FString OctagonGroup = TEXT("MMA Octagon");
			const FString OctagonTip = TEXT(" For the cage around this ring in MMA RULES matches (MMA RING: CAGE).");
			struct FOctagonPart { const TCHAR* Name; const TCHAR* What; };
			const FOctagonPart Parts[] = {
				{ TEXT("Steel"), TEXT("Steel frame and top rail") },
				{ TEXT("Padding"), TEXT("Padding along the bottom and top of the fence") },
				{ TEXT("CornerPads"), TEXT("Corner post pads") },
				{ TEXT("Net"), TEXT("Chain-link net") },
			};
			for (const FOctagonPart& Part : Parts)
			{
				RsAddLookVariable(Blueprint, FString::Printf(TEXT("Octagon%sMaterial"), Part.Name), UEdGraphSchema_K2::PC_Object,
					UMaterialInterface::StaticClass(), OctagonGroup,
					FString(Part.What) + TEXT(": your own material. Empty = the cage's own material.") + OctagonTip);
				RsAddLookVariable(Blueprint, FString::Printf(TEXT("Octagon%sColor"), Part.Name), UEdGraphSchema_K2::PC_Struct, ColorStruct,
					OctagonGroup, FString(Part.What) + TEXT(": colour (Blend_Color). Alpha 0 = not set (the original colours).") + OctagonTip,
					NoColor);
				RsAddLookVariable(Blueprint, FString::Printf(TEXT("Octagon%sTexture"), Part.Name), UEdGraphSchema_K2::PC_Object,
					UTexture2D::StaticClass(), OctagonGroup,
					FString(Part.What) + TEXT(": texture (Base_Color), e.g. a logo on the padding. Empty = keep.") + OctagonTip);
			}
			RsAddLookVariable(Blueprint, TEXT("OctagonFadeAmount"), UEdGraphSchema_K2::PC_Float, nullptr, OctagonGroup,
				TEXT("How much of the padding, steel and posts stays on the sides facing the camera: 0 = gone, 1 = solid. -1 = the mod's setting. The net stays about twice as visible.") + OctagonTip,
				TEXT("-1.0"));
		}
		if (Blueprint->NewVariables.Num() != VariablesBefore || !Blueprint->GeneratedClass)
		{
			FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
			FKismetEditorUtilities::CompileBlueprint(Blueprint);
			UEditorLoadingAndSavingUtils::SavePackages({ Blueprint->GetOutermost() }, false);
		}
		return Blueprint->GeneratedClass;
	}

	int32 RsLookSides(AActor* Look)
	{
		FIntProperty* Property = Look ? FindFProperty<FIntProperty>(Look->GetClass(), TEXT("RingSides")) : nullptr;
		return Property ? Property->GetPropertyValue_InContainer(Look) : 0;
	}

	AActor* RsFindLookFor(UWorld* World, int32 Variant)
	{
		AActor* Fallback = nullptr;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->GetClass()->GetName() != RsLookClassName)
			{
				continue;
			}
			const int32 Sides = RsLookSides(*It);
			if (Variant == 0 || Sides == Variant)
			{
				return *It;
			}
			if (Sides == 0 && !Fallback)
			{
				Fallback = *It;
			}
		}
		return Variant == 0 ? nullptr : Fallback;
	}

	AActor* RsFindLook(UWorld* World)
	{
		AActor* Editing = RsEditingRing(World);
		return RsFindLookFor(World, Editing ? RsRingVariant(Editing) : 0);
	}

	AActor* RsEnsureLook(UWorld* World, AActor* Ring, const FString& Folder)
	{
		const int32 Variant = RsRingVariant(Ring);
		if (AActor* Existing = RsFindLookFor(World, Variant))
		{
			RsEnsureLookClass(Folder);
			if (Variant > 0 && RsLookSides(Existing) == 0)
			{
				if (FIntProperty* Property = FindFProperty<FIntProperty>(Existing->GetClass(), TEXT("RingSides")))
				{
					Existing->Modify();
					Property->SetPropertyValue_InContainer(Existing, Variant);
					Existing->SetActorLabel(FString::Printf(TEXT("RingType_Look_%dSides"), Variant));
				}
			}
			return Existing;
		}
		UClass* Class = RsEnsureLookClass(Folder);
		if (!Class)
		{
			return nullptr;
		}
		FActorSpawnParameters Params;
		Params.OverrideLevel = Ring->GetLevel();
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Look = World->SpawnActor<AActor>(Class, Ring->GetActorTransform(), Params);
		if (Look)
		{
			Look->SetActorLabel(Variant > 0 ? FString::Printf(TEXT("RingType_Look_%dSides"), Variant) : FString(TEXT("RingType_Look")));
			Look->SetFolderPath(TEXT("RingType"));
			if (FIntProperty* Property = FindFProperty<FIntProperty>(Look->GetClass(), TEXT("RingSides")))
			{
				Property->SetPropertyValue_InContainer(Look, Variant);
			}
		}
		return Look;
	}

	template <typename T>
	T* RsGetObjectVariable(AActor* Actor, const FString& Name)
	{
		FObjectProperty* Property = FindFProperty<FObjectProperty>(Actor->GetClass(), FName(*Name));
		return Property ? Cast<T>(Property->GetObjectPropertyValue_InContainer(Actor)) : nullptr;
	}

	void RsSetObjectVariable(AActor* Actor, const FString& Name, UObject* Value)
	{
		if (FObjectProperty* Property = FindFProperty<FObjectProperty>(Actor->GetClass(), FName(*Name)))
		{
			Property->SetObjectPropertyValue_InContainer(Actor, Value);
		}
	}

	FName RsGetNameVariable(AActor* Actor, const FString& Name)
	{
		FNameProperty* Property = FindFProperty<FNameProperty>(Actor->GetClass(), FName(*Name));
		return Property ? Property->GetPropertyValue_InContainer(Actor) : NAME_None;
	}

	void RsSetNameVariable(AActor* Actor, const FString& Name, FName Value)
	{
		if (FNameProperty* Property = FindFProperty<FNameProperty>(Actor->GetClass(), FName(*Name)))
		{
			Property->SetPropertyValue_InContainer(Actor, Value);
		}
	}

	int32 RsGetIntVariable(AActor* Actor, const FString& Name)
	{
		FIntProperty* Property = FindFProperty<FIntProperty>(Actor->GetClass(), FName(*Name));
		return Property ? Property->GetPropertyValue_InContainer(Actor) : 0;
	}

	void RsGatherMeshes(AActor* Actor, TArray<UMeshComponent*>& Out, int32 Depth)
	{
		if (!Actor || Depth > 3)
		{
			return;
		}
		TInlineComponentArray<UActorComponent*> Components(Actor);
		for (UActorComponent* Component : Components)
		{
			if (UMeshComponent* Mesh = Cast<UMeshComponent>(Component))
			{
				Out.Add(Mesh);
			}
			else if (UChildActorComponent* Child = Cast<UChildActorComponent>(Component))
			{
				RsGatherMeshes(Child->GetChildActor(), Out, Depth + 1);
			}
		}
	}

	void RsGatherPartMeshes(AActor* Ring, const FRsPart& Part, TArray<UMeshComponent*>& Out)
	{
		TInlineComponentArray<UActorComponent*> Components(Ring);
		for (UActorComponent* Component : Components)
		{
			if (!Component->GetName().StartsWith(Part.Prefix))
			{
				continue;
			}
			if (UMeshComponent* Mesh = Cast<UMeshComponent>(Component))
			{
				Out.Add(Mesh);
			}
			else if (UChildActorComponent* Child = Cast<UChildActorComponent>(Component))
			{
				RsGatherMeshes(Child->GetChildActor(), Out, 0);
			}
		}
	}

	TMap<TWeakObjectPtr<UMaterialInstanceDynamic>, TWeakObjectPtr<UMaterialInterface>> RsPreviewSource;
	TMap<TWeakObjectPtr<UMaterialInterface>, TWeakObjectPtr<UMaterialInstanceDynamic>> RsPreviewOf;
	TWeakObjectPtr<UMaterial> RsPreviewBase;
	const TCHAR* RsPreviewMaterialName = TEXT("M_RingTypePreview");

	class FRsKeptMaterials : public FGCObject
	{
	public:
		virtual void AddReferencedObjects(FReferenceCollector& Collector) override
		{
			Collector.AddReferencedObjects(Materials);
		}

		virtual FString GetReferencerName() const override
		{
			return TEXT("AEWRingPreview");
		}

		TArray<UMaterialInterface*> Materials;
	};

	TUniquePtr<FRsKeptMaterials> RsKept;

	void RsPruneKeptMaterials()
	{
		if (!RsKept)
		{
			return;
		}
		RsKept->Materials.RemoveAll([](UMaterialInterface* Material)
		{
			const AActor* Holder = Material && !Material->IsPendingKill() ? Material->GetTypedOuter<AActor>() : nullptr;
			return !Holder || Holder->IsPendingKillPending();
		});
	}

	void RsForgetKeptMaterials(UWorld* World)
	{
		if (RsKept)
		{
			const bool bAll = World && World->WorldType == EWorldType::Editor;
			RsKept->Materials.RemoveAll([World, bAll](UMaterialInterface* Material)
			{
				return bAll || !Material || Material->GetTypedOuter<UWorld>() == World;
			});
		}
	}

	UMaterialInterface* RsUnwrapPreview(UMaterialInterface* Material)
	{
		if (UMaterialInstanceDynamic* Dynamic = Cast<UMaterialInstanceDynamic>(Material))
		{
			if (const TWeakObjectPtr<UMaterialInterface>* Source = RsPreviewSource.Find(Dynamic))
			{
				return Source->Get();
			}
		}
		return Material;
	}

	UMaterialInterface* RsBaseMaterial(UMaterialInterface* Material)
	{
		Material = RsUnwrapPreview(Material);
		if (UMaterialInstanceDynamic* Dynamic = Cast<UMaterialInstanceDynamic>(Material))
		{
			return Dynamic->Parent;
		}
		return Material;
	}

	bool RsIsGeneratedMaterial(UMaterialInterface* Material)
	{
		return Material && Material->GetName().StartsWith(TEXT("MI_RingType_"));
	}

	FName RsPickTextureParam(UMaterialInterface* Material, const FRsPart& Part, FString& OutList)
	{
		const TArray<FName> Names = RsTextureParameterNames(Material);
		for (const FName& Name : Names)
		{
			OutList += (OutList.IsEmpty() ? TEXT("") : TEXT(", ")) + Name.ToString();
		}
		if (Names.Num() == 0)
		{
			return NAME_None;
		}
		TArray<FString> Preferred;
		if (FCString::Strcmp(Part.Key, TEXT("Mat")) == 0)
		{
			Preferred.Add(TEXT("Logo"));
		}
		Preferred.Append({ TEXT("Base"), TEXT("Albedo"), TEXT("Diffuse"), TEXT("Color"), TEXT("Colour"), TEXT("Tex") });
		for (const FString& Wanted : Preferred)
		{
			for (const FName& Name : Names)
			{
				const FString ParamName = Name.ToString();
				if (ParamName.Contains(Wanted) && !ParamName.Contains(TEXT("Normal")) && !ParamName.Contains(TEXT("Mask")))
				{
					return Name;
				}
			}
		}
		return Names[0];
	}

	struct FRsApronSide
	{
		UChildActorComponent* Component = nullptr;
		float Angle = 0.f;
		int32 Side = 0;
	};

	TArray<FRsApronSide> RsApronSides(AActor* Ring)
	{
		TArray<FRsApronSide> Aprons;
		TInlineComponentArray<UChildActorComponent*> Components(Ring);
		const FTransform RingTransform = Ring->GetActorTransform();
		for (UChildActorComponent* Component : Components)
		{
			if (!Component->GetName().StartsWith(TEXT("BP_Apron")))
			{
				continue;
			}
			const FVector Local = RingTransform.InverseTransformPosition(Component->GetComponentLocation());
			if (FVector2D(Local.X, Local.Y).Size() < 100.f)
			{
				continue;
			}
			FRsApronSide Entry;
			Entry.Component = Component;
			Entry.Angle = RsNormalizeDegrees(FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X)));
			if (Entry.Angle > 359.5f)
			{
				Entry.Angle = 0.f;
			}
			Aprons.Add(Entry);
		}
		TArray<float> Angles;
		for (const FRsApronSide& Entry : Aprons)
		{
			bool bKnown = false;
			for (float Known : Angles)
			{
				bKnown |= FMath::Abs(Known - Entry.Angle) < 2.f;
			}
			if (!bKnown)
			{
				Angles.Add(Entry.Angle);
			}
		}
		Angles.Sort();
		for (FRsApronSide& Entry : Aprons)
		{
			for (int32 Index = 0; Index < Angles.Num(); ++Index)
			{
				if (FMath::Abs(Angles[Index] - Entry.Angle) < 2.f)
				{
					Entry.Side = Index + 1;
				}
			}
		}
		return Aprons;
	}

	// Puts the level's ring presets in the label of the arena they belong to, so
	// they are cooked into that arena's chunk. The label keeps its chunk.
	const TCHAR* RsTemplateEnding = TEXT("_Template");

	bool RsIsTemplateMap(const UWorld* World)
	{
		return FPackageName::GetShortName(World->GetOutermost()->GetName()).EndsWith(RsTemplateEnding);
	}

	FString RsArenaName(const UWorld* World)
	{
		FString Name = FPackageName::GetShortName(World->GetOutermost()->GetName());
		Name.RemoveFromEnd(RsTemplateEnding);
		return Name;
	}

	FString RsGameArenaFolder(const FString& Level)
	{
		static TMap<FString, FString> Known;
		if (const FString* Folder = Known.Find(Level))
		{
			return *Folder;
		}
		const FString Number = Level.Left(Level.Find(TEXT("_")) + 1);
		const FString Content = FPaths::ProjectContentDir();
		TArray<FString> Roots = { TEXT("GameData/Levels") };
		TArray<FString> Packs;
		IFileManager::Get().FindFiles(Packs, *(Content / TEXT("DLC/*")), false, true);
		Packs.Sort();
		for (const FString& Pack : Packs)
		{
			Roots.Add(TEXT("DLC") / Pack / TEXT("GameData/Levels"));
			Roots.Add(TEXT("DLC") / Pack / TEXT("GameData/Levels/Arena"));
		}
		FString Found = TEXT("/Game/GameData/Levels") / Level;
		bool bFound = false;
		for (const FString& Root : Roots)
		{
			TArray<FString> Folders;
			IFileManager::Get().FindFiles(Folders, *(Content / Root / TEXT("*")), false, true);
			for (const FString& Folder : Folders)
			{
				if (!bFound && !Number.IsEmpty() && Folder.StartsWith(Number))
				{
					Found = TEXT("/Game") / Root / Folder;
					bFound = true;
				}
			}
		}
		Known.Add(Level, Found);
		return Found;
	}

	FString RsArenaFolder(const UWorld* World)
	{
		return RsIsTemplateMap(World) ? RsGameArenaFolder(RsArenaName(World)) : FPackageName::GetLongPackagePath(World->GetOutermost()->GetName());
	}

	void RsTakeOffLabels(const TArray<UObject*>& Presets, const FString& KeepPackage)
	{
		TArray<FAssetData> Labels;
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get().GetAssetsByClass(
			UPrimaryAssetLabel::StaticClass()->GetFName(), Labels);
		TArray<UPackage*> ToSave;
		for (const FAssetData& Asset : Labels)
		{
			UPrimaryAssetLabel* Label = Asset.PackageName.ToString() == KeepPackage ? nullptr : Cast<UPrimaryAssetLabel>(Asset.GetAsset());
			const int32 Removed = !Label ? 0 : Label->ExplicitAssets.RemoveAll([&Presets](const TSoftObjectPtr<UObject>& Entry)
			{
				return Presets.Contains(Entry.Get());
			});
			if (Removed > 0)
			{
				Label->MarkPackageDirty();
				ToSave.Add(Label->GetOutermost());
			}
		}
		if (ToSave.Num() > 0)
		{
			UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
		}
	}

	FString RsLinkPresetsToGameArena(UWorld* World, const FString& Level)
	{
		const FString Prefix = TEXT("PAL_Ring_");
		const FString LabelName = Prefix + RsArenaName(World);
		const FString LabelPackage = RsArenaFolder(World) / TEXT("RingType") / LabelName;
		UPrimaryAssetLabel* Label = LoadObject<UPrimaryAssetLabel>(nullptr, *(LabelPackage + TEXT(".") + LabelName), nullptr, LOAD_NoWarn | LOAD_Quiet);
		int32 Chunk = Label ? Label->Rules.ChunkId : INDEX_NONE;
		TArray<UObject*> Missing;
		for (UObject* Preset : UAEWArenaTools::RingPresetsOf(Level))
		{
			if (!Label || !Label->ExplicitAssets.Contains(TSoftObjectPtr<UObject>(Preset)))
			{
				Missing.Add(Preset);
			}
		}
		if (!Label)
		{
			TArray<FAssetData> Labels;
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get().GetAssetsByClass(
				UPrimaryAssetLabel::StaticClass()->GetFName(), Labels);
			for (const FAssetData& Asset : Labels)
			{
				const UPrimaryAssetLabel* Other = Asset.AssetName.ToString().StartsWith(Prefix) ? Cast<UPrimaryAssetLabel>(Asset.GetAsset()) : nullptr;
				Chunk = Other ? Other->Rules.ChunkId : Chunk;
			}
			Chunk = Chunk == INDEX_NONE ? AEWPackaging::NextFreeChunkId() : Chunk;
		}
		if (!Label || Missing.Num() > 0)
		{
			RsTakeOffLabels(Missing, LabelPackage);
			TArray<UPackage*> ToSave;
			TArray<FString> PackagingLog;
			AEWPackaging::UpdateLabel(LabelPackage, Chunk, Missing, true, true, ToSave, &PackagingLog);
			UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
		}
		return FString::Printf(TEXT("ring presets of %s: in %s, chunk %d (%d added)"), *Level, *LabelName, Chunk, Missing.Num());
	}

	bool RsUsesGameArenaRings(UWorld* World)
	{
		if (!World || RsIsTemplateMap(World))
		{
			return false;
		}
		for (AActor* Ring : RsRingSet(World))
		{
			const FString Package = Ring->GetClass()->GetOutermost()->GetName();
			for (const FString& Arena : UAEWArenaTools::GameArenas())
			{
				if (Package.StartsWith(RsGameArenaFolder(Arena) + TEXT("/RingType/")))
				{
					return true;
				}
			}
		}
		return false;
	}

	FString RsLinkPresetsToArena(UWorld* World, const FString& Level)
	{
		if (RsIsTemplateMap(World))
		{
			return RsLinkPresetsToGameArena(World, Level);
		}
		const FString MapPackage = World->GetOutermost()->GetName();
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		TArray<FAssetData> InFolder;
		Registry.GetAssetsByPath(FName(*FPackageName::GetLongPackagePath(MapPackage)), InFolder, false);
		const FString OwnName = TEXT("PAL_") + FPackageName::GetShortName(MapPackage);
		UPrimaryAssetLabel* Label = nullptr;
		for (const FAssetData& Asset : InFolder)
		{
			if (Asset.AssetClass != UPrimaryAssetLabel::StaticClass()->GetFName())
			{
				continue;
			}
			if (!Label || Asset.AssetName.ToString() == OwnName)
			{
				Label = Cast<UPrimaryAssetLabel>(Asset.GetAsset());
			}
		}
		if (!Label)
		{
			return FString::Printf(TEXT("ring presets of %s: this arena has no label, so they are not packaged"), *Level);
		}
		TArray<UObject*> Missing;
		for (UObject* Preset : UAEWArenaTools::RingPresetsOf(Level))
		{
			if (!Label->ExplicitAssets.Contains(TSoftObjectPtr<UObject>(Preset)))
			{
				Missing.Add(Preset);
			}
		}
		if (Missing.Num() > 0)
		{
			RsTakeOffLabels(Missing, Label->GetOutermost()->GetName());
			TArray<UPackage*> ToSave;
			TArray<FString> PackagingLog;
			AEWPackaging::UpdateLabel(Label->GetOutermost()->GetName(), Label->Rules.ChunkId, Missing, Label->bLabelAssetsInMyDirectory,
				Label->Rules.bApplyRecursively, ToSave, &PackagingLog);
			UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
		}
		return FString::Printf(TEXT("ring presets of %s: in %s, chunk %d (%d added)"), *Level, *Label->GetName(), Label->Rules.ChunkId, Missing.Num());
	}

	bool RsWritePreset(AActor* Look, const FString& Level, int32 Sides, bool& bChanged)
	{
		UClass* LookClass = Look->GetClass();
		const FString AssetName = FString::Printf(TEXT("RSP_%s_%d"), *Level, Sides);
		const FString PackageName = TEXT("/Game/GameData/Levels/RingType/Presets/") + AssetName;
		UBlueprint* Preset = LoadObject<UBlueprint>(nullptr, *(PackageName + TEXT(".") + AssetName), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (Preset && Preset->ParentClass != LookClass)
		{
			Preset->ParentClass = LookClass;
			FBlueprintEditorUtils::RefreshAllNodes(Preset);
			FKismetEditorUtilities::CompileBlueprint(Preset);
		}
		if (!Preset)
		{
			UPackage* Package = CreatePackage(*PackageName);
			Preset = FKismetEditorUtilities::CreateBlueprint(LookClass, Package, FName(*AssetName), BPTYPE_Normal, UBlueprint::StaticClass(),
				UBlueprintGeneratedClass::StaticClass(), FName(TEXT("AEWArenaTools")));
			if (!Preset)
			{
				return false;
			}
			FAssetRegistryModule::AssetCreated(Preset);
			RsClearRingBlueprintGraphs(Preset);
			FKismetEditorUtilities::CompileBlueprint(Preset);
		}
		UObject* Defaults = Preset->GeneratedClass ? Preset->GeneratedClass->GetDefaultObject() : nullptr;
		if (!Defaults)
		{
			return false;
		}
		bChanged = false;
		for (TFieldIterator<FProperty> It(LookClass); It; ++It)
		{
			if (It->GetOwnerClass() != LookClass || !It->HasAnyPropertyFlags(CPF_Edit) || It->HasAnyPropertyFlags(CPF_Transient)
				|| It->Identical_InContainer(Defaults, Look))
			{
				continue;
			}
			if (FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(*It))
			{
				UObject* Value = ObjectProperty->GetObjectPropertyValue_InContainer(Look);
				if (Value && !Value->IsAsset() && !Value->IsA<UClass>())
				{
					continue;
				}
			}
			if (!bChanged)
			{
				Defaults->Modify();
			}
			It->CopyCompleteValue_InContainer(Defaults, Look);
			bChanged = true;
		}
		if (bChanged)
		{
			Preset->MarkPackageDirty();
			UEditorLoadingAndSavingUtils::SavePackages({ Preset->GetOutermost() }, false);
		}
		return true;
	}

	FString RsLevelOfLook(UWorld* World, AActor* Look)
	{
		FString Level;
		if (FStrProperty* LevelProperty = FindFProperty<FStrProperty>(Look->GetClass(), TEXT("ArenaLevelName")))
		{
			Level = LevelProperty->GetPropertyValue_InContainer(Look).TrimStartAndEnd();
		}
		if (Level.IsEmpty())
		{
			Level = RsArenaName(World);
		}
		return Level;
	}

	bool RsIsPresetOf(const FString& Level, const UClass* LookClass)
	{
		for (UObject* Preset : UAEWArenaTools::RingPresetsOf(Level))
		{
			const UBlueprint* Blueprint = Cast<UBlueprint>(Preset);
			if (Blueprint && Blueprint->ParentClass == LookClass)
			{
				return true;
			}
		}
		return false;
	}

	FString RsSaveArenaPreset(UWorld* World, AActor* Look)
	{
		const FString Level = RsLevelOfLook(World, Look);
		int32 Sides = 4;
		TArray<AActor*> Rings = RsAllRings(World);
		if (RsLookSides(Look) > 0)
		{
			Sides = RsLookSides(Look);
		}
		else if (Rings.Num() > 0 && Rings[0]->Tags.Contains(RsRingTypeTag))
		{
			Sides = 6;
			for (const FName& Tag : Rings[0]->Tags)
			{
				if (Tag.ToString().StartsWith(TEXT("AEWShapeSides=")))
				{
					Sides = FCString::Atoi(*Tag.ToString().Mid(14));
				}
			}
		}
		bool bChanged = false;
		if (!RsWritePreset(Look, Level, Sides, bChanged))
		{
			return TEXT("ring preset could not be made");
		}
		FString Note = FString::Printf(TEXT("ring preset RSP_%s_%d %s (the Essentials mod uses it in level %s when RING TYPE is %d SIDES)\n- %s"), *Level, Sides,
			bChanged ? TEXT("saved") : TEXT("up to date"), *Level, Sides, *RsLinkPresetsToArena(World, Level));
		for (const FString& Arena : UAEWArenaTools::GameArenas())
		{
			if (Arena != Level && RsIsPresetOf(Arena, Look->GetClass()) && RsWritePreset(Look, Arena, Sides, bChanged))
			{
				Note += FString::Printf(TEXT("\n- also %s"), *RsLinkPresetsToArena(World, Arena));
			}
		}
		return Note;
	}

	USCS_Node* RsFindInheritedNode(UClass* Class, FName Name);
	UClass* RsPlainRingClass(const AActor* Ring);

	struct FRsArenaPart
	{
		UClass* Default = nullptr;
		UClass* Arena = nullptr;
	};

	FRsArenaPart RsArenaPart(AActor* SquareRing, const TCHAR* Prefix)
	{
		FRsArenaPart Part;
		UClass* PlainClass = RsPlainRingClass(SquareRing);
		TInlineComponentArray<UChildActorComponent*> SquareParts(SquareRing);
		for (const UChildActorComponent* SquarePart : SquareParts)
		{
			const FString PartName = SquarePart->GetName();
			if (!PartName.StartsWith(Prefix) || PartName.StartsWith(TEXT("Corner_JointSet")) || PartName.StartsWith(TEXT("CornerpostSet")))
			{
				continue;
			}
			const USCS_Node* Node = RsFindInheritedNode(PlainClass, SquarePart->GetFName());
			const UChildActorComponent* Template = Node ? Cast<UChildActorComponent>(Node->ComponentTemplate) : nullptr;
			if (!Template || !SquarePart->GetChildActorClass())
			{
				continue;
			}
			if (Part.Arena && Part.Arena != SquarePart->GetChildActorClass())
			{
				return FRsArenaPart();
			}
			Part.Arena = SquarePart->GetChildActorClass();
			Part.Default = Template->GetChildActorClass();
		}
		return Part.Arena == Part.Default ? FRsArenaPart() : Part;
	}

	TMap<FName, UClass*> RsReadPartClasses(AActor* Ring)
	{
		TMap<FName, UClass*> Classes;
		TInlineComponentArray<UChildActorComponent*> Parts(Ring);
		for (const UChildActorComponent* Part : Parts)
		{
			if (UClass* PartClass = Part->GetChildActorClass())
			{
				Classes.Add(Part->GetFName(), PartClass);
			}
		}
		return Classes;
	}

	int32 RsGivePartClasses(AActor* Ring, const TMap<FName, UClass*>& Classes)
	{
		int32 Changed = 0;
		TInlineComponentArray<UChildActorComponent*> Parts(Ring);
		for (UChildActorComponent* Part : Parts)
		{
			UClass* PartClass = Classes.FindRef(Part->GetFName());
			if (PartClass && Part->GetChildActorClass() != PartClass)
			{
				Part->Modify();
				Part->SetChildActorClass(PartClass);
				++Changed;
			}
		}
		return Changed;
	}

	float RsLookNumber(AActor* Look, const TCHAR* Name, float Default);
	float RsRingTagNumber(const AActor* Ring, const TCHAR* Prefix, float Default);
	float RsNearestAngle(const float* Angles, int32 Count, float Wanted);

	int32 RsPlaceSteps(AActor* Ring, AActor* Look)
	{
		const int32 Sides = FMath::RoundToInt(RsRingTagNumber(Ring, TEXT("AEWShapeSides="), 4.f));
		if (Sides != 6 && Sides != 8)
		{
			return 0;
		}
		const FRsShapeMap Map = RsMakeShapeMap(
			312.f, RsRingTagNumber(Ring, TEXT("AEWShapeR="), 312.f), RsRingTagNumber(Ring, TEXT("AEWShapeRotation="), 0.f), Sides);
		TArray<UChildActorComponent*> Steps;
		TInlineComponentArray<UChildActorComponent*> Children(Ring);
		for (UChildActorComponent* Child : Children)
		{
			if (Child->GetName().StartsWith(TEXT("SteelStep")))
			{
				Steps.Add(Child);
			}
		}
		TArray<float> Targets;
		Targets.Add(RsNearestAngle(Map.ShapeCorners, Sides, RsLookNumber(Look, TEXT("StepAngle1"), RsStepAngles[0])));
		Targets.AddUnique(RsNearestAngle(Map.ShapeCorners, Sides, RsLookNumber(Look, TEXT("StepAngle2"), RsStepAngles[1])));
		int32 Moved = 0;
		for (float Target : Targets)
		{
			UChildActorComponent* Nearest = nullptr;
			float NearestTurn = 0.f;
			FTransform NearestLocal;
			for (UChildActorComponent* Step : Steps)
			{
				const FTransform StepLocal = Step->GetComponentTransform().GetRelativeTransform(Ring->GetActorTransform());
				const FVector Place = StepLocal.GetLocation();
				const float Turn = RsDeltaDegrees(Target, FMath::RadiansToDegrees(FMath::Atan2(Place.Y, Place.X)));
				if (!Nearest || FMath::Abs(Turn) < FMath::Abs(NearestTurn))
				{
					Nearest = Step;
					NearestTurn = Turn;
					NearestLocal = StepLocal;
				}
			}
			if (!Nearest)
			{
				break;
			}
			Steps.Remove(Nearest);
			if (FMath::Abs(NearestTurn) < 1.f)
			{
				continue;
			}
			const FVector2D Place = RsDirection(Target) * (Map.ShapeRopes / Map.CosHalfStep + RsStepOutsideRopes);
			NearestLocal.SetLocation(FVector(Place.X, Place.Y, NearestLocal.GetLocation().Z));
			NearestLocal.SetRotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(NearestTurn)) * NearestLocal.GetRotation());
			Nearest->Modify();
			RsSetRingLocalTransform(Ring, Nearest, NearestLocal);
			++Moved;
		}
		return Moved;
	}

	bool RsApplyRingParts(UWorld* World, AActor* Look, TArray<AActor*>& Rings, TArray<FString>& Lines)
	{
		struct FRsPartSlot
		{
			const TCHAR* Prefix;
			const TCHAR* Variable;
			const TCHAR* LookKey;
		};
		static const FRsPartSlot Slots[] = {
			{ TEXT("BP_Apron"), TEXT("ApronClass"), TEXT("Apron") },
			{ TEXT("BP_Ring_Mat"), TEXT("RingMatClass"), nullptr },
			{ TEXT("Turnbuckle_Cover_1"), TEXT("TurnbuckleRow1Class"), TEXT("Turnbuckle") },
			{ TEXT("Turnbuckle_Cover_2"), TEXT("TurnbuckleRow2Class"), TEXT("Turnbuckle") },
			{ TEXT("Turnbuckle_Cover_3"), TEXT("TurnbuckleRow3Class"), TEXT("Turnbuckle") },
			{ TEXT("Cornerpost"), TEXT("CornerPostClass"), TEXT("Post") },
			{ TEXT("Corner_Joint"), TEXT("CornerJointClass"), nullptr },
		};
		bool bAnyChanged = false;
		TArray<AActor*> ChangedRings;
		for (AActor* Ring : Rings)
		{
			int32 Changed = 0;
			TMap<UChildActorComponent*, int32> SideOf;
			for (const FRsApronSide& Apron : RsApronSides(Ring))
			{
				SideOf.Add(Apron.Component, Apron.Side);
			}
			const FTransform RingTransform = Ring->GetActorTransform();
			auto AngleOf = [&RingTransform](USceneComponent* Component)
			{
				const FVector Local = RingTransform.InverseTransformPosition(Component->GetComponentLocation());
				return RsNormalizeDegrees(FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X)));
			};
			TArray<float> CornerAngles;
			TInlineComponentArray<UChildActorComponent*> CornerChildren(Ring);
			for (UChildActorComponent* Child : CornerChildren)
			{
				const FString Name = Child->GetName();
				if (!(Name.StartsWith(TEXT("Turnbuckle_Cover_")) || (Name.StartsWith(TEXT("Cornerpost")) && !Name.StartsWith(TEXT("CornerpostSet")))))
				{
					continue;
				}
				const float Angle = AngleOf(Child);
				bool bKnown = false;
				for (float Known : CornerAngles)
				{
					bKnown |= FMath::Abs(RsDeltaDegrees(Known, Angle)) < 8.f;
				}
				if (!bKnown)
				{
					CornerAngles.Add(Angle);
				}
			}
			CornerAngles.Sort();
			auto CornerOf = [&CornerAngles, &AngleOf](USceneComponent* Component)
			{
				const float Angle = AngleOf(Component);
				for (int32 Index = 0; Index < CornerAngles.Num(); ++Index)
				{
					if (FMath::Abs(RsDeltaDegrees(CornerAngles[Index], Angle)) < 8.f)
					{
						return Index + 1;
					}
				}
				return 0;
			};
			for (int32 Index = 0; Index < CornerAngles.Num(); ++Index)
			{
				Lines.Add(FString::Printf(TEXT("ring parts: corner %d at %.1f degrees"), Index + 1, CornerAngles[Index]));
			}
			FRsArenaPart ArenaParts[UE_ARRAY_COUNT(Slots)];
			AActor* SquareRing = nullptr;
			for (AActor* SetRing : RsRingSet(World))
			{
				SquareRing = RsRingVariant(SetRing) == 4 ? SetRing : SquareRing;
			}
			if (SquareRing && SquareRing != Ring)
			{
				AActor* SquareLook = RsFindLookFor(World, 4);
				for (int32 SlotIndex = 0; SlotIndex < UE_ARRAY_COUNT(Slots); ++SlotIndex)
				{
					if (!SquareLook || !RsGetObjectVariable<UClass>(SquareLook, Slots[SlotIndex].Variable))
					{
						ArenaParts[SlotIndex] = RsArenaPart(SquareRing, Slots[SlotIndex].Prefix);
					}
				}
			}
			TInlineComponentArray<UChildActorComponent*> Children(Ring);
			for (UChildActorComponent* Child : Children)
			{
				const FString Name = Child->GetName();
				if (Name.StartsWith(TEXT("Corner_JointSet")) || Name.StartsWith(TEXT("CornerpostSet")))
				{
					continue;
				}
				for (const FRsPartSlot& Slot : Slots)
				{
					if (!Name.StartsWith(Slot.Prefix))
					{
						continue;
					}
					UClass* Wanted = RsGetObjectVariable<UClass>(Look, Slot.Variable);
					if (const int32* Side = Name.StartsWith(TEXT("BP_Apron")) ? SideOf.Find(Child) : nullptr)
					{
						if (UClass* SideClass = RsGetObjectVariable<UClass>(Look, FString::Printf(TEXT("ApronSide%dClass"), *Side)))
						{
							Wanted = SideClass;
						}
					}
					else if (Name.StartsWith(TEXT("Cornerpost")) || Name.StartsWith(TEXT("Turnbuckle_Cover_")))
					{
						const int32 Corner = CornerOf(Child);
						const FString Specific = Name.StartsWith(TEXT("Cornerpost"))
							? FString::Printf(TEXT("Corner%dPostClass"), Corner)
							: FString::Printf(TEXT("Corner%dRow%cClass"), Corner, Name[17]);
						if (UClass* CornerClass = Corner > 0 ? RsGetObjectVariable<UClass>(Look, Specific) : nullptr)
						{
							Wanted = CornerClass;
						}
					}
					const FRsArenaPart& ArenaPart = ArenaParts[&Slot - Slots];
					if (!Wanted && ArenaPart.Arena && Child->GetChildActorClass() == ArenaPart.Default)
					{
						Wanted = ArenaPart.Arena;
					}
					if (Wanted && Child->GetChildActorClass() != Wanted)
					{
						Child->Modify();
						Child->SetChildActorClass(Wanted);
						++Changed;
						if (Slot.LookKey)
						{
							RsSetObjectVariable(Look, FString(Slot.LookKey) + TEXT("Original"), nullptr);
							RsSetObjectVariable(Look, FString(Slot.LookKey) + TEXT("Result"), nullptr);
						}
					}
					if (Wanted && Name.StartsWith(TEXT("Turnbuckle_Cover_")) && Name.Len() >= 20 && Name[19] == TEXT('1'))
					{
						const FVector Local = Ring->GetActorTransform().InverseTransformPosition(Child->GetComponentLocation());
						Lines.Add(FString::Printf(TEXT("ring parts: %s_* row sits %.0f cm up"), *Name.Left(18), Local.Z));
					}
					break;
				}
			}
			if (Changed > 0)
			{
				Lines.Add(FString::Printf(TEXT("ring parts: %d parts of %s swapped"), Changed, *Ring->GetActorLabel()));
				ChangedRings.Add(Ring);
				bAnyChanged = true;
			}
			const int32 MovedSteps = RsPlaceSteps(Ring, Look);
			if (MovedSteps > 0)
			{
				Lines.Add(FString::Printf(TEXT("ring parts: %d steel steps of %s moved to their corners"), MovedSteps, *Ring->GetActorLabel()));
				ChangedRings.AddUnique(Ring);
				bAnyChanged = true;
			}
		}
		TArray<FName> ChangedNames;
		for (AActor* Ring : ChangedRings)
		{
			ChangedNames.Add(Ring->GetFName());
		}
		for (const FName& RingName : ChangedNames)
		{
			AActor* Current = RsFindRingByName(World, RingName);
			if (!Current)
			{
				continue;
			}
			FString SyncNote;
			if (RsSyncRingBlueprint(World, Current, SyncNote))
			{
				Lines.Add(TEXT("ring parts: ") + SyncNote);
			}
			else if (Current)
			{
				Current->MarkPackageDirty();
			}
		}
		return bAnyChanged;
	}

	bool RsApplyLook(bool bReport)
	{
		UWorld* World = RsEditorWorld();
		TArray<AActor*> Rings = World ? RsAllRings(World) : TArray<AActor*>();
		AActor* Ring = Rings.Num() > 0 ? Rings[0] : nullptr;
		AActor* Look = World ? RsFindLook(World) : nullptr;
		if (!Ring || !Look)
		{
			if (bReport)
			{
				RsReport(TEXT("No ring look in this arena. Run Make Six-Sided or Make Eight-Sided Ring first."));
			}
			return false;
		}
		TGuardValue<bool> Guard(bRsApplying, true);
		const FString Folder = RsArenaFolder(World);
		const FString Arena = RsArenaName(World);
		TArray<FString> Lines;
		TArray<UPackage*> ToSave;
		bool bLookChanged = false;
		if (RsApplyRingParts(World, Look, Rings, Lines))
		{
			Rings = RsAllRings(World);
			Ring = Rings.Num() > 0 ? Rings[0] : nullptr;
			bLookChanged = true;
			if (!Ring)
			{
				return false;
			}
		}
		for (const FRsPart& Part : RsParts)
		{
			const FString PartKey = Part.Key;
			TArray<UMeshComponent*> Meshes;
			for (AActor* EachRing : Rings)
			{
				RsGatherPartMeshes(EachRing, Part, Meshes);
			}
			if (Meshes.Num() == 0)
			{
				Lines.Add(FString::Printf(TEXT("%s: not found on the ring"), Part.Label));
				continue;
			}
			const int32 Slot = FMath::Max(0, RsGetIntVariable(Look, PartKey + TEXT("MaterialSlot")));
			UMaterialInterface* Original = RsGetObjectVariable<UMaterialInterface>(Look, PartKey + TEXT("Original"));
			UMaterialInterface* PrevResult = RsGetObjectVariable<UMaterialInterface>(Look, PartKey + TEXT("Result"));
			UMaterialInterface* Current = Slot < Meshes[0]->GetNumMaterials() ? RsBaseMaterial(Meshes[0]->GetMaterial(Slot)) : nullptr;
			if (Current && !RsIsGeneratedMaterial(Current) && Current != PrevResult && Current != Original)
			{
				Original = Current;
				RsSetObjectVariable(Look, PartKey + TEXT("Original"), Original);
				bLookChanged = true;
			}
			const FString ItemName = PartKey == TEXT("Turnbuckle") ? FString(TEXT("TurnbuckleRow1EditMaterial")) : PartKey + TEXT("EditMaterial");
			UMaterialInterface* Item = PartKey == TEXT("Mat") ? nullptr : Cast<UMaterialInterface>(RsLookObject(Look, ItemName));
			if (Item && Item != Original)
			{
				Original = Item;
				RsSetObjectVariable(Look, PartKey + TEXT("Original"), Original);
				bLookChanged = true;
			}
			if (!Original)
			{
				Lines.Add(FString::Printf(TEXT("%s: no material in slot %d"), Part.Label, Slot));
				continue;
			}
			UMaterialInterface* Result = RsGetObjectVariable<UMaterialInterface>(Look, PartKey + TEXT("Material"));
			UTexture2D* Texture = RsGetObjectVariable<UTexture2D>(Look, PartKey + TEXT("Texture"));
			FString Note;
			if (Result)
			{
				Note = FString::Printf(TEXT("material %s"), *Result->GetName());
			}
			else if (Texture)
			{
				FString List;
				FName Param = RsGetNameVariable(Look, PartKey + TEXT("TextureParameter"));
				const FName AutoParam = RsPickTextureParam(Original, Part, List);
				if (Param.IsNone())
				{
					Param = AutoParam;
					RsSetNameVariable(Look, PartKey + TEXT("TextureParameter"), Param);
					bLookChanged = true;
				}
				if (Param.IsNone())
				{
					Lines.Add(FString::Printf(
						TEXT("%s: %s has no texture parameters - pick a full material instead"), Part.Label, *Original->GetName()));
					continue;
				}
				const FString MiName = FString::Printf(TEXT("MI_RingType_%s_%s"), *PartKey, *Arena);
				const FString MiPackage = Folder / TEXT("RingType") / MiName;
				UPackage* Package = CreatePackage(*MiPackage);
				UMaterialInstanceConstant* Instance = FindObject<UMaterialInstanceConstant>(Package, *MiName);
				if (!Instance)
				{
					Instance = NewObject<UMaterialInstanceConstant>(Package, FName(*MiName), RF_Public | RF_Standalone | RF_Transactional);
					FAssetRegistryModule::AssetCreated(Instance);
				}
				Instance->Modify();
				Instance->SetParentEditorOnly(Original);
				Instance->ClearParameterValuesEditorOnly();
				Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(Param), Texture);
				Instance->PostEditChange();
				Instance->MarkPackageDirty();
				ToSave.Add(Package);
				Result = Instance;
				Note = FString::Printf(TEXT("texture %s in %s (parameters: %s)"), *Texture->GetName(), *Param.ToString(), *List);
			}
			else
			{
				Note = TEXT("game look");
			}
			if (Result != PrevResult)
			{
				RsSetObjectVariable(Look, PartKey + TEXT("Result"), Result);
				bLookChanged = true;
			}
			UMaterialInterface* Wanted = Result ? Result : Original;
			int32 ChangedSlots = 0;
			for (UMeshComponent* Mesh : Meshes)
			{
				for (int32 SlotIndex = 0; SlotIndex < Mesh->GetNumMaterials(); ++SlotIndex)
				{
					UMaterialInterface* InSlot = RsBaseMaterial(Mesh->GetMaterial(SlotIndex));
					if (InSlot && InSlot != Wanted && (InSlot == Original || InSlot == PrevResult || RsIsGeneratedMaterial(InSlot)))
					{
						if (Rings.Contains(Mesh->GetOwner()))
						{
							Mesh->Modify();
						}
						Mesh->SetMaterial(SlotIndex, Wanted);
						++ChangedSlots;
					}
				}
			}
			Lines.Add(FString::Printf(TEXT("%s: %s (%d slots on %d meshes)"), Part.Label, *Note, ChangedSlots, Meshes.Num()));
			if (PartKey != TEXT("Apron"))
			{
				continue;
			}
			const FName CommonParam = RsGetNameVariable(Look, TEXT("ApronTextureParameter"));
			for (AActor* EachRing : Rings)
			{
				for (const FRsApronSide& Apron : RsApronSides(EachRing))
				{
					if (Apron.Side < 1 || Apron.Side > 8)
					{
						continue;
					}
					const FString SideKey = FString::Printf(TEXT("ApronSide%d"), Apron.Side);
					UMaterialInterface* SideResult = RsGetObjectVariable<UMaterialInterface>(Look, SideKey + TEXT("Material"));
					UTexture2D* SideTexture = RsGetObjectVariable<UTexture2D>(Look, SideKey + TEXT("Texture"));
					FString SideNote = TEXT("common apron look");
					if (SideResult)
					{
						SideNote = FString::Printf(TEXT("material %s"), *SideResult->GetName());
					}
					else if (SideTexture)
					{
						FString List;
						const FName Param = CommonParam.IsNone() ? RsPickTextureParam(Original, Part, List) : CommonParam;
						if (!Param.IsNone())
						{
							const FString MiName = FString::Printf(TEXT("MI_RingType_%s_%s"), *SideKey, *Arena);
							UPackage* Package = CreatePackage(*(Folder / TEXT("RingType") / MiName));
							UMaterialInstanceConstant* Instance = FindObject<UMaterialInstanceConstant>(Package, *MiName);
							if (!Instance)
							{
								Instance = NewObject<UMaterialInstanceConstant>(
									Package, FName(*MiName), RF_Public | RF_Standalone | RF_Transactional);
								FAssetRegistryModule::AssetCreated(Instance);
							}
							Instance->Modify();
							Instance->SetParentEditorOnly(Original);
							Instance->ClearParameterValuesEditorOnly();
							Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(Param), SideTexture);
							Instance->PostEditChange();
							Instance->MarkPackageDirty();
							ToSave.AddUnique(Package);
							SideResult = Instance;
							SideNote = FString::Printf(TEXT("texture %s"), *SideTexture->GetName());
						}
					}
					if (RsGetObjectVariable<UMaterialInterface>(Look, SideKey + TEXT("Result")) != SideResult)
					{
						RsSetObjectVariable(Look, SideKey + TEXT("Result"), SideResult);
						bLookChanged = true;
					}
					if (SideResult)
					{
						TArray<UMeshComponent*> SideMeshes;
						RsGatherMeshes(Apron.Component->GetChildActor(), SideMeshes, 0);
						for (UMeshComponent* Mesh : SideMeshes)
						{
							for (int32 SlotIndex = 0; SlotIndex < Mesh->GetNumMaterials(); ++SlotIndex)
							{
								UMaterialInterface* InSlot = RsBaseMaterial(Mesh->GetMaterial(SlotIndex));
								if (InSlot && (InSlot == Original || InSlot == Wanted || RsIsGeneratedMaterial(InSlot)))
								{
									Mesh->SetMaterial(SlotIndex, SideResult);
								}
							}
						}
					}
					Lines.Add(FString::Printf(TEXT("apron side %d = %s at %.1f degrees: %s"), Apron.Side, *Apron.Component->GetName(),
						Apron.Angle, *SideNote));
				}
			}
		}
		if (bLookChanged)
		{
			Look->Modify();
			Look->MarkPackageDirty();
		}
		if (ToSave.Num() > 0)
		{
			UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
		}
		for (AActor* EachRing : Rings)
		{
			RsUnwrapActorTree(EachRing, 0);
			Lines.Add(RsApplyEditParams(EachRing, Look));
		}
		for (const FName& RingName : RsRingNames(World))
		{
			AActor* CageRing = RsFindRingByName(World, RingName);
			const FString CageNote = RsRefreshCage(World, CageRing, Look);
			if (!CageNote.IsEmpty())
			{
				Lines.Add(CageNote);
			}
		}
		Lines.Add(RsSaveArenaPreset(World, Look));
		GEditor->RedrawLevelEditingViewports();
		for (const FString& Line : Lines)
		{
			UE_LOG(LogAEWRingType, Log, TEXT("look: %s"), *Line);
		}
		if (bReport)
		{
			RsReport(TEXT("Ring look applied:\n- ") + FString::Join(Lines, TEXT("\n- "))
				+ TEXT("\n\nThe preset in Content/GameData/Levels/RingType/Presets is what the Essentials mod uses in game for this arena. ")
				  TEXT("It is packaged with the arena, in the arena's own chunk. Save the map to keep the editor preview."));
		}
		return true;
	}

	float RsRingRopeScale(AActor* Ring)
	{
		for (const FName& Tag : Ring->Tags)
		{
			const FString Text = Tag.ToString();
			if (Text.StartsWith(TEXT("AEWShapeRopeK=")))
			{
				const float Scale = FCString::Atof(*Text.Mid(14));
				return Scale > 0.05f ? Scale : 1.f;
			}
		}
		return 1.f;
	}

	void RsRefreshCablesIn(AActor* Actor, float Scale, int32 Depth, int32& Count)
	{
		if (!Actor || Depth > 4)
		{
			return;
		}
		TInlineComponentArray<UActorComponent*> Components(Actor);
		for (UActorComponent* Component : Components)
		{
			if (UChildActorComponent* ChildActor = Cast<UChildActorComponent>(Component))
			{
				RsRefreshCablesIn(ChildActor->GetChildActor(), Scale, Depth + 1, Count);
				continue;
			}
			USceneComponent* Cable = Cast<USceneComponent>(Component);
			if (!Cable || Cable->GetClass()->GetName() != TEXT("CableComponent"))
			{
				continue;
			}
			USceneComponent* Template = Cast<USceneComponent>(Cable->GetArchetype());
			FFloatProperty* LengthProperty = FindFProperty<FFloatProperty>(Cable->GetClass(), TEXT("CableLength"));
			FStructProperty* EndProperty = FindFProperty<FStructProperty>(Cable->GetClass(), TEXT("EndLocation"));
			if (!Template || !LengthProperty || !EndProperty)
			{
				continue;
			}
			LengthProperty->SetPropertyValue_InContainer(Cable, LengthProperty->GetPropertyValue_InContainer(Template) * Scale);
			*EndProperty->ContainerPtrToValuePtr<FVector>(Cable) = *EndProperty->ContainerPtrToValuePtr<FVector>(Template) * Scale;
			Cable->SetRelativeLocation(Template->GetRelativeLocation() * Scale);
			Cable->ReregisterComponent();
			Cable->SetComponentTickEnabled(false);
			++Count;
		}
	}

	bool RsHasMovingCable(AActor* Actor, int32 Depth)
	{
		if (!Actor || Depth > 4)
		{
			return false;
		}
		TInlineComponentArray<UActorComponent*> Components(Actor);
		for (UActorComponent* Component : Components)
		{
			if (UChildActorComponent* ChildActor = Cast<UChildActorComponent>(Component))
			{
				if (RsHasMovingCable(ChildActor->GetChildActor(), Depth + 1))
				{
					return true;
				}
			}
			else if (Component->GetClass()->GetName() == TEXT("CableComponent") && Component->IsComponentTickEnabled())
			{
				return true;
			}
		}
		return false;
	}

	int32 RsRefreshRopeCables(AActor* Ring)
	{
		int32 Count = 0;
		RsRefreshCablesIn(Ring, RsRingRopeScale(Ring), 0, Count);
		return Count;
	}

	void RsQueueApplyLook()
	{
		if (RsTickerHandle.IsValid())
		{
			return;
		}
		RsTickerHandle = FTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			RsTickerHandle.Reset();
			if (!bRsApplying && !(GEditor && GEditor->PlayWorld))
			{
				if (UWorld* World = RsEditorWorld())
				{
					if (RsUsesGameArenaRings(World))
					{
						UAEWArenaTools::CreateRingSet();
						return false;
					}
					for (AActor* Ring : RsAllRings(World))
					{
						RsRefreshRopeCables(Ring);
					}
				}
				RsApplyLook(false);
				RsPreviewTick(0.f);
			}
			return false;
		}), 0.2f);
	}
}

bool UAEWArenaTools::ApplyRingTypeLook()
{
	return RsApplyLook(true);
}

namespace
{
	FDelegateHandle RsPreviewTickerHandle;
	TMap<TWeakObjectPtr<AActor>, TArray<TWeakObjectPtr<AActor>>> RsPreviewDone;

	void RsSetActorTreeVisible(AActor* Actor, bool bVisible, int32 Depth)
	{
		if (!Actor || Depth > 4)
		{
			return;
		}
		TInlineComponentArray<UActorComponent*> Components(Actor);
		for (UActorComponent* Component : Components)
		{
			if (UChildActorComponent* Child = Cast<UChildActorComponent>(Component))
			{
				RsSetActorTreeVisible(Child->GetChildActor(), bVisible, Depth + 1);
			}
			else if (UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component))
			{
				Primitive->SetVisibility(bVisible, false);
			}
		}
	}

	const FName RsOctagonPreviewTag(TEXT("AEWOctagonPreview"));
	const FName RsOctagonPieceTag(TEXT("AEWOctagonPreviewPiece"));
	const FName RsDoorStepTag(TEXT("AEWOctagonPreviewStep"));

	bool RsIsOctagonHiddenPart(const FString& Name)
	{
		return Name.StartsWith(TEXT("BP_Ropes")) || Name.StartsWith(TEXT("Turnbuckle_Cover")) || Name.StartsWith(TEXT("SteelStep"))
			|| (Name.StartsWith(TEXT("Corner_Joint")) && !Name.StartsWith(TEXT("Corner_JointSet")))
			|| (Name.StartsWith(TEXT("Cornerpost")) && !Name.StartsWith(TEXT("CornerpostSet")));
	}

	UStaticMesh* RsLoadOctagonMesh(const FString& Name)
	{
		const FString Path = FString::Printf(TEXT("/Game/GameData/Levels/RingType/Octagon/%s.%s"), *Name, *Name);
		return LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	float RsRingTagNumber(const AActor* Ring, const TCHAR* Prefix, float Default)
	{
		for (const FName& Tag : Ring->Tags)
		{
			const FString Text = Tag.ToString();
			if (Text.StartsWith(Prefix))
			{
				return FCString::Atof(*Text.Mid(FCString::Strlen(Prefix)));
			}
		}
		return Default;
	}

	int32 RsRingSides(const AActor* Ring)
	{
		const int32 Variant = RsRingVariant(Ring);
		return Variant > 0 ? Variant : FMath::RoundToInt(RsRingTagNumber(Ring, TEXT("AEWShapeSides="), 4.f));
	}

	float RsLookNumber(AActor* Look, const TCHAR* Name, float Default)
	{
		const FFloatProperty* Property = Look ? FindFProperty<FFloatProperty>(Look->GetClass(), Name) : nullptr;
		return Property ? Property->GetPropertyValue_InContainer(Look) : Default;
	}

	float RsNearestAngle(const float* Angles, int32 Count, float Wanted)
	{
		float Nearest = Angles[0];
		for (int32 Index = 1; Index < Count; ++Index)
		{
			if (FMath::Abs(RsDeltaDegrees(Angles[Index], Wanted)) < FMath::Abs(RsDeltaDegrees(Nearest, Wanted)))
			{
				Nearest = Angles[Index];
			}
		}
		return Nearest;
	}

	struct FRsCageDoor
	{
		float Side = 0.f;
		bool bAtHighEnd = false;
	};

	FRsCageDoor RsCageDoorNear(const FRsShapeMap& Map, float Wanted)
	{
		const float Corner = RsNearestAngle(Map.ShapeCorners, Map.Sides, Wanted);
		FRsCageDoor Door;
		Door.Side = RsNearestAngle(Map.ShapeSides, Map.Sides, Wanted);
		if (Map.Sides == 4)
		{
			Door.Side = RsNormalizeDegrees(Corner - 45.f);
		}
		else if (Map.Sides == RsTriangleSides && FMath::Abs(RsDeltaDegrees(Door.Side, Corner)) > 90.f)
		{
			Door.Side = RsNormalizeDegrees(Corner + (RsDeltaDegrees(Wanted, Corner) >= 0.f ? 60.f : -60.f));
		}
		Door.bAtHighEnd = RsDeltaDegrees(Corner, Door.Side) >= 0.f;
		return Door;
	}

	struct FRsCagePiece
	{
		UStaticMesh* Mesh = nullptr;
		float Yaw = 0.f;
		FVector Scale = FVector::OneVector;
	};

	FRsCagePiece RsTurnCagePiece(UStaticMesh* Mesh, float Angle, float Fit, const bool* bDoorAtHighEnd)
	{
		FRsCagePiece Piece;
		Piece.Mesh = Mesh;
		Piece.Scale = FVector(Fit, Fit, 1.f);
		const FVector Centre = Mesh->GetBoundingBox().GetCenter();
		const float Direction = RsNormalizeDegrees(FMath::RadiansToDegrees(FMath::Atan2(Centre.Y, Centre.X)) + 45.f);
		const int32 Quarters = FMath::FloorToInt(Direction / 90.f) & 3;
		const FVector Turned = FRotator(0.f, -90.f * Quarters, 0.f).RotateVector(Centre);
		if (bDoorAtHighEnd && (Turned.Y > 0.f) != *bDoorAtHighEnd)
		{
			Piece.Scale[(Quarters & 1) ? 0 : 1] *= -1.f;
		}
		Piece.Yaw = Angle - 90.f * Quarters;
		return Piece;
	}

	TArray<FRsCagePiece> RsMmaCagePieces(AActor* Ring, int32 Sides)
	{
		TArray<FRsCagePiece> Pieces;
		if (Sides == 8)
		{
			for (int32 Side = 0; Side < 8; ++Side)
			{
				for (const TCHAR* Kind : { TEXT("Panel"), TEXT("Corner") })
				{
					if (UStaticMesh* Mesh = RsLoadOctagonMesh(FString::Printf(TEXT("SM_RingTypeOctagon_%s%d"), Kind, Side)))
					{
						FRsCagePiece Piece;
						Piece.Mesh = Mesh;
						Pieces.Add(Piece);
					}
				}
			}
			return Pieces;
		}
		UStaticMesh* SideMesh = RsLoadOctagonMesh(FString::Printf(TEXT("SM_RingTypeMma%d_Side"), Sides));
		UStaticMesh* DoorMesh = RsLoadOctagonMesh(FString::Printf(TEXT("SM_RingTypeMma%d_Door"), Sides));
		UStaticMesh* CornerMesh = RsLoadOctagonMesh(FString::Printf(TEXT("SM_RingTypeMma%d_Corner"), Sides));
		if (!SideMesh || !DoorMesh || !CornerMesh)
		{
			return Pieces;
		}
		const FRsShapeMap Map = RsMakeShapeMap(312.f, 312.f, RsRingTagNumber(Ring, TEXT("AEWShapeRotation="), 0.f), Sides);
		const float Fit = Sides == RsTriangleSides
			? (RsRingTagNumber(Ring, TEXT("AEWShapeR="), 220.f) + RsRopesToTriangleFence) / RsTriangleFence : 1.f;
		AActor* Look = RsFindLookFor(Ring->GetWorld(), Sides);
		const FRsCageDoor Doors[2] = { RsCageDoorNear(Map, RsLookNumber(Look, TEXT("StepAngle1"), RsStepAngles[0])),
			RsCageDoorNear(Map, RsLookNumber(Look, TEXT("StepAngle2"), RsStepAngles[1])) };
		for (int32 Index = 0; Index < Sides; ++Index)
		{
			const FRsCageDoor* Door = nullptr;
			for (int32 Which = 1; Which >= 0; --Which)
			{
				Door = FMath::Abs(RsDeltaDegrees(Doors[Which].Side, Map.ShapeSides[Index])) < 1.f ? &Doors[Which] : Door;
			}
			Pieces.Add(RsTurnCagePiece(Door ? DoorMesh : SideMesh, Map.ShapeSides[Index], Fit, Door ? &Door->bAtHighEnd : nullptr));
			Pieces.Add(RsTurnCagePiece(CornerMesh, Map.ShapeCorners[Index], Fit, nullptr));
		}
		return Pieces;
	}

	struct FRsDoorPlace
	{
		float Side = 0.f;
		float Along = 0.f;
	};

	TArray<FRsDoorPlace> RsCageDoorPlaces(AActor* Ring, int32 Sides)
	{
		TArray<FRsDoorPlace> Places;
		if (Sides == 8)
		{
			for (int32 Index = 0; Index < 4; ++Index)
			{
				FRsDoorPlace Place;
				Place.Side = 45.f + 90.f * Index;
				Place.Along = 23.f;
				Places.Add(Place);
			}
			return Places;
		}
		const float Fit = Sides == RsTriangleSides
			? (RsRingTagNumber(Ring, TEXT("AEWShapeR="), 220.f) + RsRopesToTriangleFence) / RsTriangleFence : 1.f;
		const float DoorCentre = Sides == RsTriangleSides ? 290.f : Sides == 4 ? 158.f : -23.f;
		const FRsShapeMap Map = RsMakeShapeMap(312.f, 312.f, RsRingTagNumber(Ring, TEXT("AEWShapeRotation="), 0.f), Sides);
		AActor* Look = RsFindLookFor(Ring->GetWorld(), Sides);
		const float Wanted[2] = { RsLookNumber(Look, TEXT("StepAngle1"), RsStepAngles[0]), RsLookNumber(Look, TEXT("StepAngle2"), RsStepAngles[1]) };
		for (float Angle : Wanted)
		{
			const FRsCageDoor Door = RsCageDoorNear(Map, Angle);
			FRsDoorPlace Place;
			Place.Side = Door.Side;
			Place.Along = DoorCentre * Fit * (Door.bAtHighEnd ? 1.f : -1.f);
			Places.Add(Place);
		}
		return Places;
	}

	UMaterialInterface* RsPreviewWrap(UMaterialInterface* Material);

	void RsAddDoorSteps(AActor* Ring, int32 Sides)
	{
		UChildActorComponent* Step = nullptr;
		TInlineComponentArray<UChildActorComponent*> Children(Ring);
		for (UChildActorComponent* Child : Children)
		{
			Step = !Step && Child->GetName().StartsWith(TEXT("SteelStep")) && Child->GetChildActor() ? Child : Step;
		}
		if (!Step)
		{
			return;
		}
		const FTransform RingTransform = Ring->GetActorTransform();
		const FTransform StepWorld = Step->GetChildActor()->GetActorTransform();
		const FTransform StepLocal = StepWorld.GetRelativeTransform(RingTransform);
		const float Facing = FMath::RadiansToDegrees(FMath::Atan2(StepLocal.GetLocation().Y, StepLocal.GetLocation().X));
		const float Out = RsRingTagNumber(Ring, TEXT("AEWShapeR="), Sides == RsTriangleSides ? 220.f : 312.f) + RsStepOutsideRopes;
		TInlineComponentArray<UStaticMeshComponent*> StepMeshes(Step->GetChildActor());
		for (const FRsDoorPlace& Place : RsCageDoorPlaces(Ring, Sides))
		{
			const FVector2D Outward = RsDirection(Place.Side);
			const FVector2D Position = Outward * Out + FVector2D(-Outward.Y, Outward.X) * Place.Along;
			FTransform Placed = StepLocal;
			Placed.SetLocation(FVector(Position.X, Position.Y, StepLocal.GetLocation().Z));
			Placed.SetRotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(Place.Side - Facing)) * StepLocal.GetRotation());
			for (UStaticMeshComponent* StepMesh : StepMeshes)
			{
				if (!StepMesh->GetStaticMesh() || StepMesh->bHiddenInGame)
				{
					continue;
				}
				UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>(Ring, NAME_None, RF_Transient | RF_TextExportTransient | RF_DuplicateTransient);
				Piece->ComponentTags.Add(RsOctagonPieceTag);
				Piece->ComponentTags.Add(RsDoorStepTag);
				Piece->SetStaticMesh(StepMesh->GetStaticMesh());
				Piece->SetMobility(EComponentMobility::Movable);
				Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Piece->SetupAttachment(Ring->GetRootComponent());
				Piece->RegisterComponent();
				Piece->SetWorldTransform(StepMesh->GetComponentTransform().GetRelativeTransform(StepWorld) * Placed * RingTransform);
				for (int32 Slot = 0; Slot < StepMesh->GetNumMaterials(); ++Slot)
				{
					Piece->SetMaterial(Slot, RsPreviewWrap(StepMesh->GetMaterial(Slot)));
				}
			}
		}
	}

	void RsOctagonPreviewLook(AActor* Ring)
	{
		AActor* Look = RsFindLookFor(Ring->GetWorld(), RsRingSides(Ring));
		TInlineComponentArray<UStaticMeshComponent*> Meshes(Ring);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (!Mesh->ComponentTags.Contains(RsOctagonPieceTag) || Mesh->ComponentTags.Contains(RsDoorStepTag) || !Mesh->GetStaticMesh())
			{
				continue;
			}
			const TArray<FStaticMaterial>& Slots = Mesh->GetStaticMesh()->GetStaticMaterials();
			for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
			{
				const FString SlotName = Slots[Slot].MaterialSlotName.ToString();
				const TCHAR* Part = SlotName.Contains(TEXT("Steel")) ? TEXT("Steel")
					: SlotName.Contains(TEXT("SeatCover")) ? TEXT("Padding")
					: SlotName.Contains(TEXT("Cussion")) ? TEXT("CornerPads")
					: SlotName.Contains(TEXT("Net")) ? TEXT("Net") : nullptr;
				UMaterialInterface* Own = nullptr;
				if (Part && Look)
				{
					if (FObjectPropertyBase* Property = FindFProperty<FObjectPropertyBase>(Look->GetClass(), *FString::Printf(TEXT("Octagon%sMaterial"), Part)))
					{
						Own = Cast<UMaterialInterface>(Property->GetObjectPropertyValue_InContainer(Look));
					}
				}
				UMaterialInterface* Base = Slots[Slot].MaterialInterface;
				FLinearColor Color(0.f, 0.f, 0.f, 0.f);
				UTexture* Texture = nullptr;
				bool bColor = false;
				if (Part && Look && !Own)
				{
					bColor = RsLookColor(Look, FString::Printf(TEXT("Octagon%sColor"), Part), Color);
					Texture = Cast<UTexture>(RsLookObject(Look, FString::Printf(TEXT("Octagon%sTexture"), Part)));
				}
				if (Own || !Base || (!bColor && !Texture))
				{
					Mesh->SetMaterial(Slot, Own);
					continue;
				}
				UMaterialInstanceDynamic* Instance = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(Slot));
				if (!Instance || Instance->Parent != Base)
				{
					Instance = UMaterialInstanceDynamic::Create(Base, Mesh);
					Mesh->SetMaterial(Slot, Instance);
				}
				if (bColor && !Texture && (FCString::Strcmp(Part, TEXT("Padding")) == 0 || FCString::Strcmp(Part, TEXT("CornerPads")) == 0))
				{
					// As in game: their textures are one flat colour, white shows the chosen colour as it is.
					Texture = LoadObject<UTexture>(nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
				}
				if (!Texture)
				{
					Base->GetTextureParameterValue(FMaterialParameterInfo(TEXT("Base_Color")), Texture);
				}
				if (Texture)
				{
					Instance->SetTextureParameterValue(TEXT("Base_Color"), Texture);
				}
				Instance->SetVectorParameterValue(TEXT("Blend_Color"), bColor ? Color : FLinearColor::White);
				Instance->SetScalarParameterValue(TEXT("Use_Blend_Color"), bColor ? 1.f : 0.f);
			}
		}
	}

	bool RsOctagonPreview(AActor* Ring)
	{
		TArray<UStaticMeshComponent*> Pieces;
		TInlineComponentArray<UStaticMeshComponent*> Meshes(Ring);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (Mesh->ComponentTags.Contains(RsOctagonPieceTag))
			{
				Pieces.Add(Mesh);
			}
		}
		const bool bWant = Ring->Tags.Contains(RsOctagonPreviewTag);
		if (!bWant)
		{
			if (Pieces.Num() == 0)
			{
				return false;
			}
			for (UStaticMeshComponent* Piece : Pieces)
			{
				Piece->DestroyComponent();
			}
			TInlineComponentArray<UChildActorComponent*> Children(Ring);
			for (UChildActorComponent* Child : Children)
			{
				if (RsIsOctagonHiddenPart(Child->GetName()))
				{
					RsSetActorTreeVisible(Child->GetChildActor(), true, 0);
				}
			}
			return true;
		}
		if (Pieces.Num() > 0)
		{
			RsOctagonPreviewLook(Ring);
			return false;
		}
		const int32 Sides = RsRingSides(Ring);
		const TArray<FRsCagePiece> Parts = RsMmaCagePieces(Ring, Sides);
		if (Parts.Num() == 0)
		{
			UE_LOG(LogAEWRingType, Verbose, TEXT("MMA cage preview: no models for %d sides in /Game/GameData/Levels/RingType/Octagon"), Sides);
			return false;
		}
		float MatTop = Ring->GetActorLocation().Z;
		bool bFoundMat = false;
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (Mesh->GetName().StartsWith(TEXT("ShapeMat")) && Mesh->GetStaticMesh() && Mesh->IsVisible())
			{
				MatTop = Mesh->Bounds.GetBox().Max.Z;
				bFoundMat = true;
			}
		}
		if (!bFoundMat)
		{
			TInlineComponentArray<UChildActorComponent*> Children(Ring);
			for (UChildActorComponent* Child : Children)
			{
				if (Child->GetName().StartsWith(TEXT("BP_Ring_Mat")) && Child->GetChildActor())
				{
					MatTop = Child->GetChildActor()->GetComponentsBoundingBox(true).Max.Z;
				}
			}
		}
		const FVector Location = Ring->GetActorLocation();
		for (const FRsCagePiece& Part : Parts)
		{
			UStaticMeshComponent* Piece = NewObject<UStaticMeshComponent>(Ring, NAME_None, RF_Transient | RF_TextExportTransient | RF_DuplicateTransient);
			Piece->ComponentTags.Add(RsOctagonPieceTag);
			Piece->SetStaticMesh(Part.Mesh);
			Piece->SetMobility(EComponentMobility::Movable);
			Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Piece->SetupAttachment(Ring->GetRootComponent());
			Piece->RegisterComponent();
			Piece->SetWorldTransform(FTransform(
				FRotator(0.f, Ring->GetActorRotation().Yaw + Part.Yaw, 0.f), FVector(Location.X, Location.Y, MatTop - 10.f), Part.Scale));
		}
		RsAddDoorSteps(Ring, Sides);
		RsOctagonPreviewLook(Ring);
		return true;
	}

	void RsPreviewCageHide(AActor* Ring)
	{
		if (!Ring->Tags.Contains(RsOctagonPreviewTag))
		{
			return;
		}
		TInlineComponentArray<UChildActorComponent*> Children(Ring);
		for (UChildActorComponent* Child : Children)
		{
			if (RsIsOctagonHiddenPart(Child->GetName()))
			{
				RsSetActorTreeVisible(Child->GetChildActor(), false, 0);
			}
		}
	}

	void RsHidePadsBehindTallOnes(const TInlineComponentArray<UChildActorComponent*>& Children)
	{
		for (const UChildActorComponent* Tall : Children)
		{
			const UClass* Class = Tall->GetChildActorClass();
			if (!Class || !Class->GetName().StartsWith(TEXT("BP_TB_Cover_Type02")) || !Tall->GetName().StartsWith(TEXT("Turnbuckle_Cover_1")))
			{
				continue;
			}
			for (UChildActorComponent* Other : Children)
			{
				const FString Name = Other->GetName();
				if ((Name.StartsWith(TEXT("Turnbuckle_Cover_2")) || Name.StartsWith(TEXT("Turnbuckle_Cover_3")))
					&& FVector::DistXY(Other->GetComponentLocation(), Tall->GetComponentLocation()) < 60.f)
				{
					RsSetActorTreeVisible(Other->GetChildActor(), false, 0);
				}
			}
		}
	}

	bool RsPreviewRingAsInGame(AActor* Ring)
	{
		if (RsOctagonPreview(Ring))
		{
			RsPreviewDone.Remove(Ring);
		}
		bool bHasShapeMat = false;
		bool bHasSquarePreview = false;
		TInlineComponentArray<UStaticMeshComponent*> OwnMeshes(Ring);
		for (UStaticMeshComponent* Mesh : OwnMeshes)
		{
			if (Mesh->GetName().StartsWith(TEXT("ShapeMat")) && Mesh->GetStaticMesh())
			{
				bHasShapeMat = true;
				bHasSquarePreview |= Mesh->ComponentTags.Contains(FName(TEXT("AEWShapeSquarePreview")));
			}
		}
		const bool bShaped = Ring->Tags.Contains(RsRingTypeTag) || (bHasShapeMat && !bHasSquarePreview);
		const bool bMatReplaced = bShaped || bHasShapeMat || Ring->Tags.Contains(FName(TEXT("AEWShapeLookSquare")));
		TArray<TWeakObjectPtr<AActor>> ChildActors;
		TInlineComponentArray<UChildActorComponent*> Children(Ring);
		for (UChildActorComponent* Child : Children)
		{
			ChildActors.Add(Child->GetChildActor());
		}
		ChildActors.Add(bMatReplaced ? Ring : nullptr);
		ChildActors.Add(bShaped ? Ring : nullptr);
		TArray<TWeakObjectPtr<AActor>>* Previous = RsPreviewDone.Find(Ring);
		if (Previous && *Previous == ChildActors)
		{
			return false;
		}
		RsPreviewDone.Add(Ring, ChildActors);
		RsRefreshRopeCables(Ring);
		for (UChildActorComponent* Child : Children)
		{
			const FString Name = Child->GetName();
			AActor* ChildActor = Child->GetChildActor();
			if (!ChildActor)
			{
				continue;
			}
			if (Name.StartsWith(TEXT("BP_Ring_Mat")))
			{
				RsSetActorTreeVisible(ChildActor, !bMatReplaced, 0);
			}
			else if (Name.StartsWith(TEXT("Corner_Joint")))
			{
				TInlineComponentArray<UMeshComponent*> Meshes(ChildActor);
				for (UMeshComponent* Mesh : Meshes)
				{
					if (Mesh->GetName().StartsWith(TEXT("SkeletalMesh")))
					{
						Mesh->SetVisibility(!bShaped, false);
					}
				}
			}
			if (bShaped && RsHangsOnDroppedPart(Ring, Child))
			{
				RsSetActorTreeVisible(ChildActor, false, 0);
			}
		}
		RsHidePadsBehindTallOnes(Children);
		RsPreviewCageHide(Ring);
	return true;
	}

	UMaterialInterface* RsPreviewWrap(UMaterialInterface* Material)
	{
		UMaterial* Base = RsPreviewBase.Get();
		if (!Material || !Base || Material->GetBaseMaterial() == Base || !RsIsCookedAsset(Material->GetBaseMaterial()))
		{
			return Material;
		}
		const FRsPreviewLook Values = RsReadGameLook(Material);
		if (!Values.Base)
		{
			return Material;
		}
		const TWeakObjectPtr<UMaterialInstanceDynamic>* Cached = RsPreviewOf.Find(Material);
		UMaterialInstanceDynamic* Preview = Cached ? Cached->Get() : nullptr;
		if (!Preview || Preview->Parent != Base)
		{
			Preview = UMaterialInstanceDynamic::Create(Base, GetTransientPackage());
			RsPreviewSource.Add(Preview, Material);
			RsPreviewOf.Add(Material, Preview);
		}
		if (RsKept && Material->IsA<UMaterialInstanceDynamic>() && Material->GetTypedOuter<AActor>())
		{
			RsKept->Materials.AddUnique(Material);
		}
		RsFillPreview(Preview, Values);
		return Preview;
	}

	void RsPreviewPartMaterials(AActor* Actor, int32 Depth)
	{
		if (!Actor || Depth > 4)
		{
			return;
		}
		TInlineComponentArray<UActorComponent*> Components(Actor);
		for (UActorComponent* Component : Components)
		{
			if (UChildActorComponent* Child = Cast<UChildActorComponent>(Component))
			{
				if (Depth > 0 || !Child->GetName().StartsWith(TEXT("BP_Ring_Mat")))
				{
					RsPreviewPartMaterials(Child->GetChildActor(), Depth + 1);
				}
				continue;
			}
			UMeshComponent* Mesh = Cast<UMeshComponent>(Component);
			if (!Mesh || Depth == 0)
			{
				continue;
			}
			for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
			{
				UMaterialInterface* Current = Mesh->GetMaterial(Slot);
				UMaterialInterface* Wrapped = RsPreviewWrap(Current);
				if (Wrapped != Current)
				{
					Mesh->SetMaterial(Slot, Wrapped);
				}
			}
		}
	}

	void RsUnwrapActorTree(AActor* Actor, int32 Depth)
	{
		if (!Actor || Depth > 4)
		{
			return;
		}
		TInlineComponentArray<UActorComponent*> Components(Actor);
		for (UActorComponent* Component : Components)
		{
			if (UChildActorComponent* Child = Cast<UChildActorComponent>(Component))
			{
				RsUnwrapActorTree(Child->GetChildActor(), Depth + 1);
				continue;
			}
			UMeshComponent* Mesh = Cast<UMeshComponent>(Component);
			if (!Mesh || Depth == 0)
			{
				continue;
			}
			for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
			{
				UMaterialInterface* Current = Mesh->GetMaterial(Slot);
				UMaterialInterface* Source = RsUnwrapPreview(Current);
				if (Source && Source != Current)
				{
					Mesh->SetMaterial(Slot, Source);
				}
			}
		}
	}

	bool RsIsPreviewWithoutSource(UMaterialInterface* Material)
	{
		const UMaterialInstanceDynamic* Dynamic = Cast<UMaterialInstanceDynamic>(Material);
		if (!Dynamic || !Dynamic->Parent || Dynamic->Parent->GetName() != RsPreviewMaterialName)
		{
			return false;
		}
		UMaterialInterface* Source = RsUnwrapPreview(Material);
		return !Source || Source == Material;
	}

	void RsGatherLostMaterials(AActor* Actor, bool bEmptyToo, int32 Depth, TArray<UMeshComponent*>& Out)
	{
		if (!Actor || Depth > 4)
		{
			return;
		}
		TInlineComponentArray<UActorComponent*> Components(Actor);
		for (UActorComponent* Component : Components)
		{
			if (UChildActorComponent* Child = Cast<UChildActorComponent>(Component))
			{
				RsGatherLostMaterials(Child->GetChildActor(), bEmptyToo, Depth + 1, Out);
				continue;
			}
			UMeshComponent* Mesh = Cast<UMeshComponent>(Component);
			if (!Mesh || Depth == 0)
			{
				continue;
			}
			const UMeshComponent* Default = Cast<UMeshComponent>(Mesh->GetArchetype());
			for (int32 Slot = 0; Slot < Mesh->OverrideMaterials.Num(); ++Slot)
			{
				UMaterialInterface* Material = Mesh->OverrideMaterials[Slot];
				const bool bEmptyByDefault = Default && Default->OverrideMaterials.IsValidIndex(Slot) && !Default->OverrideMaterials[Slot];
				if (Material ? RsIsPreviewWithoutSource(Material) : bEmptyToo && !bEmptyByDefault)
				{
					Out.Add(Mesh);
					break;
				}
			}
		}
	}

	void RsResetToDefaultMaterials(UMeshComponent* Mesh)
	{
		const UMeshComponent* Default = Cast<UMeshComponent>(Mesh->GetArchetype());
		const TArray<UMaterialInterface*> Wanted = Default ? Default->OverrideMaterials : TArray<UMaterialInterface*>();
		Mesh->EmptyOverrideMaterials();
		for (int32 Slot = 0; Slot < Wanted.Num(); ++Slot)
		{
			Mesh->SetMaterial(Slot, Wanted[Slot]);
		}
	}

	TMap<TWeakObjectPtr<AActor>, int32> RsRestoreCount;

	bool RsRestoreLostMaterials(AActor* Ring)
	{
		const int32 Times = RsRestoreCount.FindRef(Ring);
		if (Times >= 5)
		{
			return false;
		}
		TArray<UMeshComponent*> Lost;
		RsGatherLostMaterials(Ring, Times == 0, 0, Lost);
		if (Lost.Num() == 0)
		{
			return false;
		}
		RsRestoreCount.Add(Ring, Times + 1);
		RsUnwrapActorTree(Ring, 0);
		for (UMeshComponent* Mesh : Lost)
		{
			RsResetToDefaultMaterials(Mesh);
		}
		const int32 Count = Lost.Num();
		Ring->RerunConstructionScripts();
		UE_LOG(LogAEWRingType, Log, TEXT("preview: %s had %d parts without their game material, made again"), *Ring->GetActorLabel(), Count);
		return true;
	}

	UMaterialInterface* RsGameMatMaterial(AActor* Ring)
	{
		TInlineComponentArray<UChildActorComponent*> Children(Ring);
		for (UChildActorComponent* Child : Children)
		{
			AActor* MatActor = Child->GetName().StartsWith(TEXT("BP_Ring_Mat")) ? Child->GetChildActor() : nullptr;
			if (!MatActor)
			{
				continue;
			}
			TInlineComponentArray<UMeshComponent*> Meshes(MatActor);
			for (UMeshComponent* Mesh : Meshes)
			{
				if (Mesh->GetNumMaterials() > 0 && Mesh->GetMaterial(0))
				{
					return Mesh->GetMaterial(0);
				}
			}
		}
		return nullptr;
	}

	void RsPreviewShapeMatEdits(AActor* Ring, AActor* Look)
	{
		UMaterialInterface* EditMaterial = Look ? Cast<UMaterialInterface>(RsLookObject(Look, TEXT("MatEditMaterial"))) : nullptr;
		FRsPreviewLook Values = RsReadGameLook(EditMaterial ? EditMaterial : RsGameMatMaterial(Ring));
		if (UTexture* Logo = Look ? Cast<UTexture>(RsLookObject(Look, TEXT("MatLogoTexture"))) : nullptr)
		{
			Values.Logo = Logo;
		}
		FLinearColor Color(0.f, 0.f, 0.f, 0.f);
		if (Look && RsLookColor(Look, TEXT("MatBlendColor"), Color))
		{
			Values.Color = Color;
		}
		TInlineComponentArray<UStaticMeshComponent*> Meshes(Ring);
		for (UStaticMeshComponent* Mesh : Meshes)
		{
			if (!Mesh->GetName().StartsWith(TEXT("ShapeMat")))
			{
				continue;
			}
			for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
			{
				UMaterialInstanceConstant* Preview = Cast<UMaterialInstanceConstant>(Mesh->GetMaterial(Slot));
				if (Preview && Preview->GetName().StartsWith(TEXT("MI_RingTypePreview_")) && Preview->Parent
					&& Preview->Parent->GetName() == RsPreviewMaterialName)
				{
					RsFillPreview(Preview, Values);
				}
			}
		}
	}

	bool RsLookColor(AActor* Look, const FString& Name, FLinearColor& Out)
	{
		FStructProperty* Property = Look ? FindFProperty<FStructProperty>(Look->GetClass(), FName(*Name)) : nullptr;
		if (!Property || Property->Struct != TBaseStructure<FLinearColor>::Get())
		{
			return false;
		}
		const FLinearColor Value = *Property->ContainerPtrToValuePtr<FLinearColor>(Look);
		if (Value.A <= 0.f)
		{
			return false;
		}
		Out = Value;
		return true;
	}

	UObject* RsLookObject(AActor* Look, const FString& Name)
	{
		FObjectPropertyBase* Property = Look ? FindFProperty<FObjectPropertyBase>(Look->GetClass(), FName(*Name)) : nullptr;
		return Property ? Property->GetObjectPropertyValue_InContainer(Look) : nullptr;
	}

	struct FRsEditValues
	{
		UObject* Material = nullptr;
		FLinearColor Color = FLinearColor(0.f, 0.f, 0.f, 0.f);
		UObject* Texture = nullptr;
		bool bSet = false;
	};

	void RsTakeEditValues(AActor* Look, const FString& Prefix, FRsEditValues& Values)
	{
		if (!Look)
		{
			return;
		}
		if (UObject* Material = RsLookObject(Look, Prefix + TEXT("EditMaterial")))
		{
			Values.Material = Values.Material ? Values.Material : Material;
			Values.bSet = true;
		}
		FLinearColor Color(0.f, 0.f, 0.f, 0.f);
		if (Values.Color.A <= 0.f && RsLookColor(Look, Prefix + TEXT("BlendColor"), Color))
		{
			Values.Color = Color;
			Values.bSet = true;
		}
		if (UObject* Texture = RsLookObject(Look, Prefix + TEXT("BlendTexture")))
		{
			Values.Texture = Values.Texture ? Values.Texture : Texture;
			Values.bSet = true;
		}
	}

	void RsTakeOwnLook(AActor* Look, const FString& ResultName, FRsEditValues& Values)
	{
		UObject* Own = Values.Material ? nullptr : RsLookObject(Look, ResultName);
		if (Own)
		{
			Values.Material = Own;
			Values.bSet = true;
		}
	}

	template <typename FillFn>
	bool RsCallActorFunction(UObject* Target, const TCHAR* FunctionName, FillFn Fill)
	{
		UFunction* Function = Target ? Target->FindFunction(FName(FunctionName)) : nullptr;
		if (!Function)
		{
			return false;
		}
		uint8* Parms = (uint8*)FMemory_Alloca(FMath::Max<int32>(Function->ParmsSize, 1));
		FMemory::Memzero(Parms, Function->ParmsSize);
		for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			It->InitializeValue_InContainer(Parms);
		}
		Fill(Function, Parms);
		FEditorScriptExecutionGuard AllowScript;
		Target->ProcessEvent(Function, Parms);
		for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			It->DestroyValue_InContainer(Parms);
		}
		return true;
	}

	void RsSetParm(UFunction* Function, uint8* Parms, const TCHAR* Name, const void* Value)
	{
		if (FProperty* Property = Function->FindPropertyByName(FName(Name)))
		{
			Property->CopyCompleteValue(Property->ContainerPtrToValuePtr<void>(Parms), Value);
		}
	}

	bool RsCallEditParam(AActor* Part, const FRsEditValues& Values)
	{
		return RsCallActorFunction(Part, TEXT("SetEditParam"), [&Values](UFunction* Function, uint8* Parms)
		{
			RsSetParm(Function, Parms, TEXT("Material"), &Values.Material);
			RsSetParm(Function, Parms, TEXT("BlendColor"), &Values.Color);
			RsSetParm(Function, Parms, TEXT("Color"), &Values.Color);
			RsSetParm(Function, Parms, TEXT("BlendTextru"), &Values.Texture);
			RsSetParm(Function, Parms, TEXT("BlendTexture"), &Values.Texture);
			RsSetParm(Function, Parms, TEXT("LogoTextrue"), &Values.Texture);
		});
	}

	bool RsCallSetColor(AActor* Part, const FLinearColor& Color)
	{
		return RsCallActorFunction(Part, TEXT("SetColor"), [&Color](UFunction* Function, uint8* Parms)
		{
			RsSetParm(Function, Parms, TEXT("Color"), &Color);
		});
	}

	bool RsCallSetColors(AActor* Part, const TArray<FLinearColor>& Colors)
	{
		return RsCallActorFunction(Part, TEXT("SetColors"), [&Colors](UFunction* Function, uint8* Parms)
		{
			RsSetParm(Function, Parms, TEXT("Colors"), &Colors);
		});
	}

	TArray<FLinearColor> RsRingColorArray(AActor* Ring, const TCHAR* Name)
	{
		TArray<FLinearColor> Result;
		FArrayProperty* Property = FindFProperty<FArrayProperty>(Ring->GetClass(), FName(Name));
		FStructProperty* Inner = Property ? CastField<FStructProperty>(Property->Inner) : nullptr;
		if (Inner && Inner->Struct == TBaseStructure<FLinearColor>::Get())
		{
			Result = *Property->ContainerPtrToValuePtr<TArray<FLinearColor>>(Ring);
		}
		return Result;
	}

	float RsRingLocalAngle(AActor* Ring, USceneComponent* Component, float& OutDistance)
	{
		const FVector Local = Ring->GetActorTransform().InverseTransformPosition(Component->GetComponentLocation());
		OutDistance = FVector2D(Local.X, Local.Y).Size();
		float Angle = RsNormalizeDegrees(FMath::RadiansToDegrees(FMath::Atan2(Local.Y, Local.X)));
		return Angle > 359.5f ? 0.f : Angle;
	}

	int32 RsAddUniqueAngle(TArray<float>& Angles, float Angle, float Tolerance)
	{
		for (float Known : Angles)
		{
			if (FMath::Abs(RsDeltaDegrees(Known, Angle)) < Tolerance)
			{
				return Angles.Num();
			}
		}
		Angles.Add(Angle);
		return Angles.Num();
	}

	int32 RsSortedSlot(const TArray<float>& Angles, float Angle, float Tolerance)
	{
		int32 Slot = 1;
		for (float Known : Angles)
		{
			if (FMath::Abs(RsDeltaDegrees(Known, Angle)) >= Tolerance && Known < Angle)
			{
				++Slot;
			}
		}
		return Slot;
	}

	FString RsApplyEditParams(AActor* Ring, AActor* Look)
	{
		if (!Ring)
		{
			return FString();
		}
		TInlineComponentArray<UChildActorComponent*> Children(Ring);
		TMap<UChildActorComponent*, float> Angles;
		TArray<float> SideAngles;
		TArray<float> CornerAngles;
		bool bShaped = false;
		for (UChildActorComponent* Child : Children)
		{
			const FString Name = Child->GetName();
			bShaped |= Name.Contains(TEXT("_Shape"));
			float Distance = 0.f;
			const float Angle = RsRingLocalAngle(Ring, Child, Distance);
			if (Distance < 100.f)
			{
				continue;
			}
			Angles.Add(Child, Angle);
			if (Name.StartsWith(TEXT("BP_Apron")))
			{
				RsAddUniqueAngle(SideAngles, Angle, 2.f);
			}
			else if (Name.StartsWith(TEXT("Turnbuckle_Cover_")) || (Name.StartsWith(TEXT("Cornerpost")) && !Name.StartsWith(TEXT("CornerpostSet"))))
			{
				RsAddUniqueAngle(CornerAngles, Angle, 8.f);
			}
		}
		TArray<FLinearColor> RopeColors = RsRingColorArray(Ring, TEXT("RopeColors"));
		RopeColors.SetNum(3);
		bool bRopeSet = false;
		for (int32 Rope = 0; Rope < 3; ++Rope)
		{
			FLinearColor Color(0.f, 0.f, 0.f, 0.f);
			if (RsLookColor(Look, FString::Printf(TEXT("Rope%dColor"), Rope + 1), Color))
			{
				RopeColors[Rope] = Color;
				bRopeSet = true;
			}
		}
		const TArray<FLinearColor> PostColors = RsRingColorArray(Ring, TEXT("CornerPostColors"));
		FLinearColor JointColor(0.f, 0.f, 0.f, 0.f);
		const bool bJointSet = RsLookColor(Look, TEXT("CornerJointColor"), JointColor);
		int32 Aprons = 0;
		int32 Pads = 0;
		int32 Ropes = 0;
		int32 Posts = 0;
		int32 Mats = 0;
		for (UChildActorComponent* Child : Children)
		{
			AActor* Part = Child->GetChildActor();
			const FString Name = Child->GetName();
			const bool bClone = Name.Contains(TEXT("_Shape"));
			const float* Angle = Angles.Find(Child);
			if (!Part)
			{
				continue;
			}
			if (Name.StartsWith(TEXT("BP_Apron")))
			{
				FRsEditValues Values;
				if (Angle)
				{
					const FString Side = FString::Printf(TEXT("ApronSide%d"), RsSortedSlot(SideAngles, *Angle, 2.f));
					RsTakeOwnLook(Look, Side + TEXT("Result"), Values);
					RsTakeEditValues(Look, Side, Values);
				}
				RsTakeOwnLook(Look, TEXT("ApronResult"), Values);
				RsTakeEditValues(Look, TEXT("Apron"), Values);
				Aprons += Values.bSet && RsCallEditParam(Part, Values) ? 1 : 0;
			}
			else if (Name.StartsWith(TEXT("Turnbuckle_Cover_")) && Name.Len() > 17 && Name[17] >= TCHAR('1') && Name[17] <= TCHAR('3'))
			{
				FRsEditValues Values;
				if (Angle)
				{
					RsTakeEditValues(Look, FString::Printf(TEXT("Corner%dRow%c"), RsSortedSlot(CornerAngles, *Angle, 8.f), Name[17]), Values);
				}
				RsTakeOwnLook(Look, TEXT("TurnbuckleResult"), Values);
				RsTakeEditValues(Look, FString::Printf(TEXT("TurnbuckleRow%c"), Name[17]), Values);
				Pads += Values.bSet && RsCallEditParam(Part, Values) ? 1 : 0;
			}
			else if (Name.StartsWith(TEXT("BP_Ropes")))
			{
				Ropes += (bRopeSet || bClone) && RsCallSetColors(Part, RopeColors) ? 1 : 0;
			}
			else if (Name.StartsWith(TEXT("Cornerpost")) && !Name.StartsWith(TEXT("CornerpostSet")))
			{
				FLinearColor Color(0.f, 0.f, 0.f, 0.f);
				bool bHave = Angle && RsLookColor(Look, FString::Printf(TEXT("Corner%dPostColor"), RsSortedSlot(CornerAngles, *Angle, 8.f)), Color);
				bHave = bHave || RsLookColor(Look, TEXT("PostColor"), Color);
				if (!bHave && bClone && Angle && PostColors.Num() > 0)
				{
					float BestDifference = 999.f;
					for (UChildActorComponent* Other : Children)
					{
						const FString OtherName = Other->GetName();
						const float* OtherAngle = Angles.Find(Other);
						if (!OtherAngle || OtherName.Contains(TEXT("_Shape")) || !OtherName.StartsWith(TEXT("Cornerpost")) || OtherName.Len() < 11)
						{
							continue;
						}
						const int32 Index = OtherName[10] - TCHAR('1');
						const float Difference = FMath::Abs(RsDeltaDegrees(*OtherAngle, *Angle));
						if (Index >= 0 && Index < PostColors.Num() && Difference < BestDifference)
						{
							BestDifference = Difference;
							Color = PostColors[Index];
							bHave = true;
						}
					}
				}
				Posts += bHave && RsCallSetColor(Part, Color) ? 1 : 0;
			}
			else if (Name.StartsWith(TEXT("Corner_Joint")) && !Name.StartsWith(TEXT("Corner_JointSet")) && bJointSet)
			{
				RsCallSetColor(Part, JointColor);
			}
			else if (Name.StartsWith(TEXT("BP_Ring_Mat")))
			{
				FRsEditValues Values;
				Values.Material = RsLookObject(Look, TEXT("MatEditMaterial"));
				Values.Texture = RsLookObject(Look, TEXT("MatLogoTexture"));
				Values.bSet = Values.Material || Values.Texture;
				FLinearColor Color(0.f, 0.f, 0.f, 0.f);
				if (RsLookColor(Look, TEXT("MatBlendColor"), Color))
				{
					Values.Color = Color;
					Values.bSet = true;
				}
				Mats += Values.bSet && RsCallEditParam(Part, Values) ? 1 : 0;
			}
		}
		RsPreviewShapeMatEdits(Ring, Look);
		return FString::Printf(TEXT("Create an Arena settings: %d aprons, %d turnbuckle pads, %d rope sets, %d posts, %d mat%s%s"), Aprons, Pads,
			Ropes, Posts, Mats, bJointSet ? TEXT(", corner joint") : TEXT(""), bShaped ? TEXT(" (shape copies included)") : TEXT(""));
	}

	TMap<TWeakObjectPtr<AActor>, bool> RsSetHiddenState;

	void RsSetTreeHiddenInEditor(AActor* Actor, bool bHidden, int32 Depth)
	{
		if (!Actor || Depth > 5)
		{
			return;
		}
		if (Actor->IsTemporarilyHiddenInEditor() != bHidden)
		{
			Actor->SetIsTemporarilyHiddenInEditor(bHidden);
		}
		TInlineComponentArray<UChildActorComponent*> Children(Actor);
		for (UChildActorComponent* Child : Children)
		{
			RsSetTreeHiddenInEditor(Child->GetChildActor(), bHidden, Depth + 1);
		}
	}

	void RsUpdateRingSetVisibility(UWorld* World, bool bForce)
	{
		TArray<AActor*> Set = RsRingSet(World);
		if (Set.Num() == 0)
		{
			return;
		}
		AActor* Editing = RsEditingRing(World);
		bool bNoRing = false;
		for (AActor* Ring : Set)
		{
			bNoRing |= Ring->Tags.Contains(RsArenaNoRingTag);
		}
		for (AActor* Ring : Set)
		{
			const bool bHidden = bNoRing || Ring != Editing;
			const bool* Last = RsSetHiddenState.Find(Ring);
			if (!bForce && Last && *Last == bHidden && Ring->IsTemporarilyHiddenInEditor() == bHidden)
			{
				continue;
			}
			RsSetHiddenState.Add(Ring, bHidden);
			RsSetTreeHiddenInEditor(Ring, bHidden, 0);
			const FName WallTag(*(TEXT("AEWShapeWallOf_") + Ring->GetName()));
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				if (It->Tags.Contains(WallTag) && It->IsTemporarilyHiddenInEditor() != bHidden)
				{
					It->SetIsTemporarilyHiddenInEditor(bHidden);
				}
			}
		}
	}

	const TCHAR* RsApronFolder = TEXT("/Game/GameData/Levels/RingType/Aprons/");

	UTexture2D* RsApronTexture(const FString& Design, int32 Sides, bool bSmallLogo)
	{
		const FString Name = FString::Printf(TEXT("%s_%dSides%s"), *Design, Sides, bSmallLogo ? TEXT("_Small") : TEXT(""));
		const FString Package = RsApronFolder + Name;
		if (!FindPackage(nullptr, *Package) && !FPackageName::DoesPackageExist(Package))
		{
			return nullptr;
		}
		return LoadObject<UTexture2D>(nullptr, *(Package + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}

	TMap<TWeakObjectPtr<UMaterialInstanceDynamic>, TWeakObjectPtr<UTexture2D>> RsApronTextureOf;

	void RsFitAprons(AActor* Ring)
	{
		const TArray<FRsApronSide> Sides = RsApronSides(Ring);
		int32 SideCount = 0;
		for (const FRsApronSide& Side : Sides)
		{
			SideCount = FMath::Max(SideCount, Side.Side);
		}
		UMaterial* Base = RsPreviewBase.Get();
		if (!Base || (SideCount != 3 && SideCount != 6 && SideCount != 8))
		{
			return;
		}
		TArray<UMeshComponent*> Meshes;
		TArray<UMaterialInterface*> Materials;
		TArray<FString> Names;
		TArray<int32> Places;
		for (const FRsApronSide& Side : Sides)
		{
			UMeshComponent* Mesh = nullptr;
			if (AActor* Apron = Side.Component->GetChildActor())
			{
				TInlineComponentArray<USkinnedMeshComponent*> Skinned(Apron);
				for (USkinnedMeshComponent* Candidate : Skinned)
				{
					Mesh = !Mesh && Candidate->SkeletalMesh ? Candidate : Mesh;
				}
			}
			UMaterialInterface* Material = Mesh ? RsUnwrapPreview(Mesh->GetMaterial(0)) : nullptr;
			const UTexture* Texture = Material ? RsTextureInChain(Material, TEXT("Base_Color")) : nullptr;
			Meshes.Add(Mesh);
			Materials.Add(Material);
			Names.Add(Texture ? Texture->GetName() : FString());
			Places.Add(FMath::FloorToInt(RsNormalizeDegrees(Side.Angle - 180.f) * SideCount / 360.f + 0.51f) % SideCount);
		}
		for (int32 Index = 0; Index < Meshes.Num(); ++Index)
		{
			if (Names[Index].IsEmpty())
			{
				continue;
			}
			bool bSmallLogo = SideCount != 3 && (Places[Index] & 1) != 0;
			for (int32 Other = 0; Other < Meshes.Num(); ++Other)
			{
				const int32 Apart = (Places[Other] - Places[Index] + SideCount) % SideCount;
				if ((Apart == 1 || Apart == SideCount - 1) && Names[Other] != Names[Index])
				{
					bSmallLogo = false;
				}
			}
			UTexture2D* Wanted = bSmallLogo ? RsApronTexture(Names[Index], SideCount, true) : nullptr;
			Wanted = Wanted ? Wanted : RsApronTexture(Names[Index], SideCount, false);
			UMaterialInstanceDynamic* Shown = Cast<UMaterialInstanceDynamic>(Meshes[Index]->GetMaterial(0));
			const TWeakObjectPtr<UTexture2D>* Now = Shown ? RsApronTextureOf.Find(Shown) : nullptr;
			if (!Wanted || (Now && Now->Get() == Wanted))
			{
				continue;
			}
			UMaterialInstanceDynamic* Preview = UMaterialInstanceDynamic::Create(Base, GetTransientPackage());
			FRsPreviewLook Values = RsReadGameLook(Materials[Index]);
			Values.Base = Wanted;
			RsFillPreview(Preview, Values);
			RsPreviewSource.Add(Preview, Materials[Index]);
			RsApronTextureOf.Add(Preview, Wanted);
			if (RsKept && Materials[Index]->IsA<UMaterialInstanceDynamic>() && Materials[Index]->GetTypedOuter<AActor>())
			{
				RsKept->Materials.AddUnique(Materials[Index]);
			}
			Meshes[Index]->SetMaterial(0, Preview);
		}
	}

	bool RsPreviewTick(float)
	{
		if (!GEngine || (GEditor && GEditor->PlayWorld))
		{
			return true;
		}
		for (auto It = RsPreviewDone.CreateIterator(); It; ++It)
		{
			if (!It->Key.IsValid())
			{
				It.RemoveCurrent();
			}
		}
		RsPruneKeptMaterials();
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (!World || (Context.WorldType != EWorldType::Editor && Context.WorldType != EWorldType::EditorPreview))
			{
				continue;
			}
			bool bChildrenChanged = false;
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				if (RsIsRingClass(It->GetClass()) && !It->IsChildActor() && !It->IsTemplate())
				{
					if (Context.WorldType == EWorldType::Editor)
					{
						const FString Folder = RsArenaFolder(World);
						if (!RsPreviewBase.IsValid() || !RsPreviewBase->GetOutermost()->GetName().StartsWith(Folder + TEXT("/")))
						{
							RsPreviewBase = RsEnsurePreviewMaterial(Folder);
						}
						if (RsRestoreLostMaterials(*It))
						{
							RsQueueApplyLook();
						}
					}
					if (RsPreviewRingAsInGame(*It))
					{
						bChildrenChanged = true;
						RsUnwrapActorTree(*It, 0);
						RsApplyEditParams(*It, RsFindLookFor(World, RsRingVariant(*It)));
					}
					if (RsHasMovingCable(*It, 0))
					{
						RsRefreshRopeCables(*It);
					}
					RsPreviewPartMaterials(*It, 0);
					RsFitAprons(*It);
				}
			}
			if (Context.WorldType == EWorldType::Editor)
			{
				RsUpdateRingSetVisibility(World, bChildrenChanged);
			}
		}
		return true;
	}
}

void UAEWArenaTools::RegisterRingTypeLookHooks()
{
	RsKept = MakeUnique<FRsKeptMaterials>();
	RsWorldCleanupHandle = FWorldDelegates::OnWorldCleanup.AddLambda([](UWorld* World, bool, bool)
	{
		RsForgetKeptMaterials(World);
	});
	RsPreSaveHandle = FEditorDelegates::PreSaveWorld.AddLambda([](uint32, UWorld* World)
	{
		if (World && World->WorldType == EWorldType::Editor)
		{
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				if (RsIsRingClass(It->GetClass()) && !It->IsChildActor())
				{
					RsUnwrapActorTree(*It, 0);
				}
			}
		}
	});
	RsPreviewTickerHandle = FTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&RsPreviewTick), 0.5f);
	RsPropertyHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda([](UObject* Object, FPropertyChangedEvent&)
	{
		if (!bRsApplying && Object && Object->GetClass()->GetName() == RsLookClassName && !Object->HasAnyFlags(RF_ClassDefaultObject))
		{
			RsQueueApplyLook();
		}
	});
	RsMapOpenedHandle = FEditorDelegates::OnMapOpened.AddLambda([](const FString&, bool)
	{
		RsQueueApplyLook();
	});
}

void UAEWArenaTools::UnregisterRingTypeLookHooks()
{
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(RsPropertyHandle);
	FEditorDelegates::OnMapOpened.Remove(RsMapOpenedHandle);
	FWorldDelegates::OnWorldCleanup.Remove(RsWorldCleanupHandle);
	FEditorDelegates::PreSaveWorld.Remove(RsPreSaveHandle);
	RsApronTextureOf.Reset();
	RsKept.Reset();
	if (RsPreviewTickerHandle.IsValid())
	{
		FTicker::GetCoreTicker().RemoveTicker(RsPreviewTickerHandle);
		RsPreviewTickerHandle.Reset();
	}
	RsPreviewDone.Reset();
	if (RsTickerHandle.IsValid())
	{
		FTicker::GetCoreTicker().RemoveTicker(RsTickerHandle);
		RsTickerHandle.Reset();
	}
}

namespace
{
	void RsCloneAttachedChildren(AActor* Ring, USceneComponent* Source, USceneComponent* Copy, int32 Depth)
	{
		if (Depth > 4)
		{
			return;
		}
		const TArray<USceneComponent*> Children = Source->GetAttachChildren();
		for (USceneComponent* Child : Children)
		{
			if (!Child || Child->GetOwner() != Ring || Cast<UChildActorComponent>(Child) || Child->ComponentTags.Contains(RsPartTag))
			{
				continue;
			}
			const FTransform CopyRingLocal = Copy->GetComponentTransform().GetRelativeTransform(Ring->GetActorTransform());
			USceneComponent* ChildCopy = RsAddInstanceComponent(
				Ring, Child->GetClass(), Child->GetName() + TEXT("_Shape"), Copy, Child->GetRelativeTransform() * CopyRingLocal);
			RsCopyComponentSettings(Child, ChildCopy);
			ChildCopy->ComponentTags.AddUnique(RsPartTag);
			ChildCopy->SetRelativeScale3D(Child->GetRelativeScale3D());
			RsFinishInstanceComponent(Ring, ChildCopy);
			RsCloneAttachedChildren(Ring, Child, ChildCopy, Depth + 1);
		}
	}

	TSet<FName> RsNodesToRemove;
	const FName RsSquarePreviewTag(TEXT("AEWShapeSquarePreview"));
	const FName RsLookSquareTag(TEXT("AEWShapeLookSquare"));

	void RsRemoveSquarePreview(AActor* Ring)
	{
		TArray<UActorComponent*> InstanceComponents = Ring->GetInstanceComponents();
		for (UActorComponent* Component : InstanceComponents)
		{
			if (Component && Component->ComponentTags.Contains(RsSquarePreviewTag))
			{
				Component->Modify();
				Ring->RemoveInstanceComponent(Component);
				Component->DestroyComponent();
			}
		}
		TInlineComponentArray<UActorComponent*> AllComponents(Ring);
		for (UActorComponent* Component : AllComponents)
		{
			if (Component->CreationMethod == EComponentCreationMethod::SimpleConstructionScript
				&& Component->ComponentTags.Contains(RsSquarePreviewTag))
			{
				RsNodesToRemove.Add(Component->GetFName());
			}
		}
		Ring->Tags.Remove(RsLookSquareTag);
	}

	int32 RsRemoveShapeOn(UWorld* World, AActor* Ring)
	{
		Ring->Modify();
		int32 Count = 0;
		{
			TInlineComponentArray<UActorComponent*> AllComponents(Ring);
			for (UActorComponent* Component : AllComponents)
			{
				if (Component->CreationMethod == EComponentCreationMethod::SimpleConstructionScript
					&& Component->ComponentTags.Contains(RsPartTag))
				{
					RsNodesToRemove.Add(Component->GetFName());
					++Count;
				}
			}
		}
		TArray<UActorComponent*> InstanceComponents = Ring->GetInstanceComponents();
		for (UActorComponent* Component : InstanceComponents)
		{
			if (Component && Component->ComponentTags.Contains(RsPartTag))
			{
				Component->Modify();
				Ring->RemoveInstanceComponent(Component);
				Component->DestroyComponent();
				++Count;
			}
		}
		TInlineComponentArray<USceneComponent*> Components(Ring);
		for (USceneComponent* Component : Components)
		{
			UChildActorComponent* HiddenChild = Cast<UChildActorComponent>(Component);
			if (HiddenChild && RsHangsOnDroppedPart(Ring, HiddenChild))
			{
				RsSetActorTreeVisible(HiddenChild->GetChildActor(), true, 0);
			}
		}
		for (USceneComponent* Component : Components)
		{
			Component->ComponentTags.Remove(RsDroppedTag);
			for (int32 TagIndex = Component->ComponentTags.Num() - 1; TagIndex >= 0; --TagIndex)
			{
				const FString Tag = Component->ComponentTags[TagIndex].ToString();
				if (Tag.StartsWith(RsOrigPrefix))
				{
					FTransform Original;
					TArray<float> Extra;
					if (RsTagToTransform(Tag.Mid(FCString::Strlen(RsOrigPrefix)), Original, Extra))
					{
						Component->Modify();
						Component->SetRelativeTransform(Original);
						if (UBoxComponent* Box = Cast<UBoxComponent>(Component))
						{
							if (Extra.Num() >= 3)
							{
								Box->SetBoxExtent(FVector(Extra[0], Extra[1], Extra[2]), false);
							}
						}
						++Count;
					}
					Component->ComponentTags.RemoveAt(TagIndex);
				}
				else if (Tag.StartsWith(RsOrigClassPrefix))
				{
					if (UChildActorComponent* Child = Cast<UChildActorComponent>(Component))
					{
						Child->Modify();
						Child->SetChildActorClass(LoadClass<AActor>(nullptr, *Tag.Mid(FCString::Strlen(RsOrigClassPrefix))));
						++Count;
					}
					Component->ComponentTags.RemoveAt(TagIndex);
				}
			}
		}
		TArray<AActor*> Walls;
		const FName OwnWallsTag(*(TEXT("AEWShapeWallOf_") + Ring->GetName()));
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (!It->Tags.Contains(RsPartTag))
			{
				continue;
			}
			bool bOtherRing = false;
			for (const FName& Tag : It->Tags)
			{
				bOtherRing |= Tag.ToString().StartsWith(TEXT("AEWShapeWallOf_")) && Tag != OwnWallsTag;
			}
			if (!bOtherRing)
			{
				Walls.Add(*It);
			}
		}
		for (AActor* Wall : Walls)
		{
			World->EditorDestroyActor(Wall, true);
			++Count;
		}
		Ring->Tags.RemoveAll([](const FName& Tag) { return Tag.ToString().StartsWith(TEXT("AEWShape")); });
		Ring->MarkPackageDirty();
		UEditorLoadingAndSavingUtils::SavePackages({ Ring->GetOutermost() }, false);
		RsRefreshRopeCables(Ring);
		GEditor->RedrawLevelEditingViewports();
		UE_LOG(LogAEWRingType, Log, TEXT("ring shape removed: %d pieces restored or deleted"), Count);
		return Count;
	}

	int32 RsMakeShapeOn(UWorld* World, AActor* Ring, int32 Sides, FString& OutMsg)
	{
		if (FMath::Abs(Ring->GetActorRotation().Pitch) + FMath::Abs(Ring->GetActorRotation().Roll) > 1.f)
		{
			OutMsg = FString::Printf(TEXT("%s is tilted. Level it before changing its shape."), *Ring->GetActorLabel());
			return -1;
		}
		const UAEWArenaMakerSettings* Settings = GetDefault<UAEWArenaMakerSettings>();
		if (Ring->Tags.Contains(RsRingTypeTag))
		{
			RsRemoveShapeOn(World, Ring);
		}
		RsRemoveSquarePreview(Ring);

		Ring->Modify();
		const FTransform RingTransform = Ring->GetActorTransform();
		const float SquareRopes = RsMeasureSquareRopes(Ring);
		const float ShapeRopes = Sides == RsTriangleSides ? Settings->RingTypeTriangleRopeDistance : Settings->RingTypeRopeDistance;
		const FRsShapeMap Map = RsMakeShapeMap(SquareRopes, ShapeRopes, Settings->RingTypeRotation, Sides);
		const FString ShapeTitle = Map.Sides == RsTriangleSides ? TEXT("Three-sided") : Map.Sides == 8 ? TEXT("Eight-sided") : TEXT("Six-sided");
		const TArray<float> StepAngles = RsSteelStepAngles(Map);
		TArray<FString> Notes;

		struct FPart
		{
			USceneComponent* Component;
			ERsKind Kind;
			int32 SquareIndex;
			FTransform Local;
			FVector OriginalScale;
			FVector OriginalExtent;
		};
		TArray<FPart> Candidates;
		TArray<FString> Sample;
		int32 Checked = 0;
		int32 SkippedCount = 0;
		int32 CentreCount = 0;
		TInlineComponentArray<USceneComponent*> AllComponents(Ring);
		for (USceneComponent* Component : AllComponents)
		{
			if (!Component || Component == Ring->GetRootComponent() || Component->GetOwner() != Ring
				|| Component->ComponentTags.Contains(RsPartTag))
			{
				continue;
			}
			++Checked;
			const FString SkippedBecause = RsSkippedAncestorName(Ring, Component);
			if (!SkippedBecause.IsEmpty())
			{
				if (Sample.Num() < 12)
				{
					Sample.Add(FString::Printf(TEXT("%s skipped (inside %s)"), *Component->GetName(), *SkippedBecause));
				}
				++SkippedCount;
				continue;
			}
			const FTransform Local = Component->GetComponentTransform().GetRelativeTransform(RingTransform);
			int32 Index;
			const ERsKind Kind = RsClassifyPosition(Local.GetLocation(), Index);
			if (Sample.Num() < 12)
			{
				Sample.Add(FString::Printf(TEXT("%s at (%.0f, %.0f)"), *Component->GetName(), Local.GetLocation().X, Local.GetLocation().Y));
			}
			if (Kind == ERsKind::Center)
			{
				++CentreCount;
				continue;
			}
			const UBoxComponent* SourceBox = Cast<UBoxComponent>(Component);
			Candidates.Add({ Component, Kind, Index, Local, Component->GetRelativeScale3D(),
				SourceBox ? SourceBox->GetUnscaledBoxExtent() : FVector::ZeroVector });
		}
		TArray<FPart> Parts;
		for (const FPart& Candidate : Candidates)
		{
			bool bInsideOtherPart = false;
			for (USceneComponent* Parent = Candidate.Component->GetAttachParent(); Parent && !bInsideOtherPart;
				Parent = Parent->GetAttachParent())
			{
				bInsideOtherPart = Candidates.ContainsByPredicate([Parent](const FPart& Other) { return Other.Component == Parent; });
			}
			if (!bInsideOtherPart)
			{
				Parts.Add(Candidate);
			}
		}
		Notes.Add(FString::Printf(TEXT("checked %d ring components: %d parts to move, %d near the centre, %d skipped"), Checked,
			Parts.Num(), CentreCount, SkippedCount));
		if (Parts.Num() == 0)
		{
			Notes.Add(FString::Printf(TEXT("no ring parts found away from the centre; ring root is %s; first components seen: %s"),
				Ring->GetRootComponent() ? *Ring->GetRootComponent()->GetName() : TEXT("none"), *FString::Join(Sample, TEXT(", "))));
		}

		int32 Moved = 0;
		int32 Cloned = 0;
		TArray<USceneComponent*> NewComps;
		for (const FPart& Part : Parts)
		{
			Part.Component->Modify();
			RsRememberOriginal(Part.Component);
			if (Part.Kind == ERsKind::Side)
			{
				const int32 ShapeIndex = Map.ShapeSideOfSquareSide[Part.SquareIndex];
				float TangentScale;
				const FTransform Mapped = RsPushRopesOut(Part.Component->GetName(),
					RsMapSidePart(Map, Part.Local, Map.SquareSides[Part.SquareIndex], Map.ShapeSides[ShapeIndex], TangentScale),
					Map.ShapeSides[ShapeIndex]);
				RsSetRingLocalTransform(Ring, Part.Component, Mapped);
				RsApplyTangentScale(Part.Component, Mapped, Map.ShapeSides[ShapeIndex], TangentScale);
			}
			else
			{
				const float ShapeAngle = Part.Component->GetName().StartsWith(TEXT("SteelStep"))
					? StepAngles[0]
					: Map.ShapeCorners[Map.ShapeCornerOfSquareCorner[Part.SquareIndex]];
				RsSetRingLocalTransform(Ring, Part.Component,
					RsMapCornerFor(Part.Component->GetName(), Map, Part.Local, Map.SquareCorners[Part.SquareIndex], ShapeAngle));
			}
			if (RsIsDroppedPosition(Map, Part.Kind == ERsKind::Side, Part.SquareIndex))
			{
				Part.Component->ComponentTags.AddUnique(RsDroppedTag);
			}
			++Moved;
		}

		for (int32 ShapeIndex = 0; ShapeIndex < Map.Sides; ++ShapeIndex)
		{
			for (int32 Pass = 0; Pass < 2; ++Pass)
			{
				const bool bSide = Pass == 0;
				if (bSide ? !Map.bShapeSideIsNew[ShapeIndex] : !Map.bShapeCornerIsNew[ShapeIndex])
				{
					continue;
				}
				const int32 SourceSquare = bSide ? Map.SquareSideOfShapeSide[ShapeIndex] : Map.SquareCornerOfShapeCorner[ShapeIndex];
				const float ShapeAngle = bSide ? Map.ShapeSides[ShapeIndex] : Map.ShapeCorners[ShapeIndex];
				for (const FPart& Part : Parts)
				{
					if (Part.Kind != (bSide ? ERsKind::Side : ERsKind::Corner) || Part.SquareIndex != SourceSquare
						|| RsIsNeverCloned(Part.Component->GetName()))
					{
						continue;
					}
					float TangentScale = 1.f;
					const FTransform Mapped = bSide
						? RsPushRopesOut(Part.Component->GetName(),
							RsMapSidePart(Map, Part.Local, Map.SquareSides[SourceSquare], ShapeAngle, TangentScale), ShapeAngle)
						: RsMapCornerFor(Part.Component->GetName(), Map, Part.Local, Map.SquareCorners[SourceSquare], ShapeAngle);
					const FString Wanted = FString::Printf(
						TEXT("%s_Shape%d"), *RsClonePrefix(Part.Component->GetName()), FMath::RoundToInt(ShapeAngle));
					USceneComponent* Clone = RsAddInstanceComponent(
						Ring, Part.Component->GetClass(), Wanted, Part.Component->GetAttachParent(), Mapped);
					RsCopyComponentSettings(Part.Component, Clone);
					Clone->ComponentTags.AddUnique(RsPartTag);
					Clone->SetRelativeScale3D(Part.OriginalScale);
					if (UBoxComponent* CloneBox = Cast<UBoxComponent>(Clone))
					{
						CloneBox->SetBoxExtent(Part.OriginalExtent, false);
					}
					if (bSide)
					{
						RsApplyTangentScale(Clone, Mapped, ShapeAngle, TangentScale);
					}
					RsFinishInstanceComponent(Ring, Clone);
					RsCloneAttachedChildren(Ring, Part.Component, Clone, 0);
					NewComps.Add(Clone);
					++Cloned;
				}
			}
		}

		for (const FPart& Part : Parts)
		{
			if (Part.Kind != ERsKind::Corner || !Part.Component->GetName().StartsWith(TEXT("SteelStep")))
			{
				continue;
			}
			for (int32 StepIndex = 1; StepIndex < StepAngles.Num(); ++StepIndex)
			{
				const float ShapeAngle = StepAngles[StepIndex];
				const FTransform Mapped = RsMapSteelStep(Map, Part.Local, Map.SquareCorners[Part.SquareIndex], ShapeAngle);
				USceneComponent* Clone = RsAddInstanceComponent(Ring, Part.Component->GetClass(),
					FString::Printf(TEXT("SteelStep_Shape%d"), FMath::RoundToInt(ShapeAngle)), Part.Component->GetAttachParent(), Mapped);
				RsCopyComponentSettings(Part.Component, Clone);
				Clone->ComponentTags.AddUnique(RsPartTag);
				Clone->SetRelativeScale3D(Part.Component->GetRelativeScale3D());
				RsFinishInstanceComponent(Ring, Clone);
				++Cloned;
			}
			Notes.Add(FString::Printf(TEXT("%d steel steps (corners)"), StepAngles.Num()));
		}

		Notes.Add(TEXT("square ring walls kept; in game the Essentials mod removes them unless RING TYPE is SQUARE"));

		TArray<FRsWallRow> Walls;
		FString WallNote;
		int32 WallCount = 0;
		if (Map.Sides == RsTriangleSides)
		{
			WallNote = TEXT("the Essentials mod shapes the ring walls in game");
		}
		else if (RsReadSquareWalls(Walls, WallNote))
		{
			ULevel* Level = Ring->GetLevel();
			Level->Modify();
			int32 Index = 0;
			for (const FRsWallRow& Wall : Walls)
			{
				const FTransform Local = Wall.DefaultTransform;
				int32 WallSquare;
				const ERsKind Kind = RsClassifyPosition(Local.GetLocation(), WallSquare);
				if (Kind == ERsKind::Center)
				{
					if (AActor* WallActor = RsSpawnWall(
							World, Level, Wall, Wall.DefaultTransform * RingTransform, 1.f, 0.f, false, Index++))
					{
						WallActor->Tags.Add(FName(*(TEXT("AEWShapeWallOf_") + Ring->GetName())));
						++WallCount;
					}
					continue;
				}
				for (int32 ShapeIndex = 0; ShapeIndex < Map.Sides; ++ShapeIndex)
				{
					const bool bSide = Kind == ERsKind::Side;
					const int32 SourceSquare = bSide ? Map.SquareSideOfShapeSide[ShapeIndex] : Map.SquareCornerOfShapeCorner[ShapeIndex];
					if (SourceSquare != WallSquare)
					{
						continue;
					}
					const float SquareAngle = bSide ? Map.SquareSides[WallSquare] : Map.SquareCorners[WallSquare];
					const float ShapeAngle = bSide ? Map.ShapeSides[ShapeIndex] : Map.ShapeCorners[ShapeIndex];
					float TangentScale = 1.f;
					const FTransform Mapped = bSide ? RsMapSidePart(Map, Local, SquareAngle, ShapeAngle, TangentScale)
													: RsMapCornerFor(Wall.Type == 1 ? TEXT("Post_Wall") : TEXT("Wall"), Map, Local, SquareAngle, ShapeAngle);
					if (AActor* WallActor = RsSpawnWall(
							World, Level, Wall, Mapped * RingTransform, TangentScale, ShapeAngle, bSide, Index++))
					{
						WallActor->Tags.Add(FName(*(TEXT("AEWShapeWallOf_") + Ring->GetName())));
						++WallCount;
					}
				}
			}
		}
		Notes.Add(FString::Printf(TEXT("%s; %d shape walls placed"), *WallNote, WallCount));

		FRsSquareMat Mat;
		FString MatNote;
		bool bMatBuilt = false;
		if (RsReadSquareMat(Ring, Mat, MatNote))
		{
			const FString Folder = RsArenaFolder(World);
			FString MeshPath;
			UStaticMesh* Mesh = RsBuildShapeMatMesh(Folder,
				FString::Printf(TEXT("%s_%dSides"), *RsArenaName(World), Map.Sides), Map, Mat, MeshPath);
			if (Mesh)
			{
				UStaticMeshComponent* ShapeMat = Cast<UStaticMeshComponent>(RsAddInstanceComponent(
					Ring, UStaticMeshComponent::StaticClass(), TEXT("ShapeMat"), Ring->GetRootComponent(), FTransform::Identity));
				ShapeMat->SetStaticMesh(Mesh);
				ShapeMat->SetMobility(Ring->GetRootComponent()->Mobility);
				ShapeMat->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				ShapeMat->ComponentTags.Append(Mat.Mesh->ComponentTags);
				FString PreviewNote;
				if (UMaterialInstanceConstant* Preview = RsMakePreviewInstance(
						Folder, RsArenaName(World), Mat.Mesh->GetMaterial(0), PreviewNote))
				{
					ShapeMat->SetMaterial(0, Preview);
					ShapeMat->SetMaterial(1, Preview);
				}
				Notes.Add(PreviewNote + TEXT("; in game the Essentials mod puts the arena's own mat material (logo and colour) on it"));
				RsFinishInstanceComponent(Ring, ShapeMat);
				UEditorLoadingAndSavingUtils::SavePackages({ Mesh->GetOutermost() }, false);
				Notes.Add(FString::Printf(TEXT("shaped mat %s (%s); the square mat stays underneath for the game's floor checks and is hidden in game by the Essentials mod"), *MeshPath, *MatNote));
				bMatBuilt = true;
			}
		}
		if (!bMatBuilt)
		{
			Notes.Add(TEXT("mat not built in the editor (") + MatNote
				+ TEXT("); the game sets this arena's mat when the match starts, so the Essentials mod builds the shaped mat in game"));
		}

		if (AActor* Look = RsEnsureLook(World, Ring, RsArenaFolder(World)))
		{
			Notes.Add(FString::Printf(
				TEXT("ring look: select %s (World Outliner folder RingType) to change the mat, aprons, turnbuckle pads, posts and ropes"),
				*Look->GetActorLabel()));
		}

		const float RopeK = ((Map.ShapeRopes + RsRopeOutset) * Map.TanHalfStep) / Map.SquareRopes;
		Ring->Tags.AddUnique(RsRingTypeTag);
		Ring->Tags.Add(FName(*FString::Printf(TEXT("AEWShapeRopeK=%.4f"), RopeK)));
		Ring->Tags.Add(FName(*FString::Printf(TEXT("AEWShapeR=%.1f"), Map.ShapeRopes)));
		Ring->Tags.Add(FName(*FString::Printf(TEXT("AEWShapeSides=%d"), Map.Sides)));
		Ring->Tags.Add(FName(*FString::Printf(TEXT("AEWShapeSquareR=%.1f"), Map.SquareRopes)));
		Ring->Tags.Add(FName(*FString::Printf(TEXT("AEWShapeRotation=%.1f"), Settings->RingTypeRotation)));
		if (!bMatBuilt)
		{
			Ring->Tags.Add(FName(TEXT("AEWShapeMatAtRuntime")));
		}
		Ring->MarkPackageDirty();
		UEditorLoadingAndSavingUtils::SavePackages({ Ring->GetOutermost() }, false);
		RsRefreshRopeCables(Ring);
		GEditor->RedrawLevelEditingViewports();

		FString Message = FString::Printf(
			TEXT("%s ring made.\n\n")
			TEXT("Moved %d ring parts onto the new shape and added %d new ones (ropes, aprons, posts, turnbuckles, gameplay areas).\n")
			TEXT("Square ropes at %.0f cm, new ropes at %.0f cm, rope length x%.3f in game."),
			*ShapeTitle, Moved, Cloned, SquareRopes, Map.ShapeRopes, RopeK);
		for (const FString& Note : Notes)
		{
			Message += TEXT("\n- ") + Note;
		}
		Message += TEXT("\n\nThe Essentials UE4SS mod must be installed for the new sides to play in game. ")
			TEXT("Options > Match > RING TYPE: SQUARE puts the square ring back in game; any other choice keeps this shape.");
		OutMsg = Message;
		return Moved + Cloned;
	}
}

int32 UAEWArenaTools::RemoveRingType()
{
	UWorld* World = RsEditorWorld();
	TArray<AActor*> Rings = World ? RsAllRings(World) : TArray<AActor*>();
	if (Rings.Num() == 0)
	{
		RsReport(TEXT("Open an arena with a ring first."));
		return -1;
	}
	const FScopedTransaction Transaction(LOCTEXT("RemoveShape", "Remove Ring Type"));
	int32 Count = 0;
	for (const FName& RingName : RsRingNames(World))
	{
		AActor* Ring = RsFindRingByName(World, RingName);
		if (!Ring)
		{
			continue;
		}
		Count += FMath::Max(0, RsRemoveShapeOn(World, Ring));
		FString SyncNote;
		RsSyncRingBlueprint(World, Ring, SyncNote);
	}
	RsQueueApplyLook();
	return Count;
}

namespace
{
	int32 RsMakeShapedRings(int32 Sides)
	{
		UWorld* World = RsEditorWorld();
		TArray<AActor*> Rings = World ? RsAllRings(World) : TArray<AActor*>();
		if (Rings.Num() == 0)
		{
			RsReport(TEXT("Open an arena with a ring (BP_Ring) first."));
			return -1;
		}
		const FScopedTransaction Transaction(LOCTEXT("MakeShape", "Change Ring Type"));
		int32 Total = 0;
		FString Report;
		const TArray<FName> RingNames = RsRingNames(World);
		for (int32 RingIndex = 0; RingIndex < RingNames.Num(); ++RingIndex)
		{
			FString Message;
			AActor* Ring = RsFindRingByName(World, RingNames[RingIndex]);
			if (!Ring)
			{
				continue;
			}
			FString SyncNote;
			const bool bBlueprintRing = Cast<UBlueprint>(Ring->GetClass()->ClassGeneratedBy) != nullptr;
			if (bBlueprintRing && Ring->Tags.Contains(RsRingTypeTag))
			{
				RsRemoveShapeOn(World, Ring);
				RsSyncRingBlueprint(World, Ring, SyncNote);
				if (!Ring)
				{
					continue;
				}
			}
			const int32 Changed = RsMakeShapeOn(World, Ring, Sides, Message);
			Total += FMath::Max(0, Changed);
			if (bBlueprintRing && Changed > 0 && RsSyncRingBlueprint(World, Ring, SyncNote))
			{
				Message += TEXT("\n\n") + SyncNote;
			}
			if (Rings.Num() > 1)
			{
				Report += FString::Printf(TEXT("RING %d\n"), RingIndex + 1);
			}
			Report += Message + TEXT("\n\n");
		}
		RsReport(Report.TrimEnd());
		RsQueueApplyLook();
		return Total;
	}
}

int32 UAEWArenaTools::MakeThreeSidedRing()
{
	return RsMakeShapedRings(3);
}

int32 UAEWArenaTools::MakeSixSidedRing()
{
	return RsMakeShapedRings(6);
}

int32 UAEWArenaTools::MakeEightSidedRing()
{
	return RsMakeShapedRings(8);
}

namespace
{
	const FName RsRing2Tag(TEXT("AEWRing2"));
	const FName RsDoublePartTag(TEXT("AEWDoubleRingPart"));

	UStaticMesh* RsBuildBridgeMesh(const FString& Folder, const FString& ArenaName, float Length, float Width, float Thickness,
		UMaterialInterface* Material, FString& OutPath)
	{
		const FString Name = TEXT("SM_DoubleRingBridge_") + ArenaName;
		const FString PackageName = Folder / TEXT("RingType") / Name;
		UPackage* Package = CreatePackage(*PackageName);
		UStaticMesh* Mesh = FindObject<UStaticMesh>(Package, *Name);
		if (!Mesh)
		{
			Mesh = NewObject<UStaticMesh>(Package, FName(*Name), RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Mesh);
		}
		Mesh->Modify();
		const float HalfLength = Length * 0.5f;
		const float HalfWidth = Width * 0.5f;
		FMeshDescription Description;
		FStaticMeshAttributes Attributes(Description);
		Attributes.Register();
		TVertexAttributesRef<FVector> Positions = Attributes.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector2D> Uvs = Attributes.GetVertexInstanceUVs();
		TVertexInstanceAttributesRef<FVector> Normals = Attributes.GetVertexInstanceNormals();
		TPolygonGroupAttributesRef<FName> SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();
		Uvs.SetNumIndices(1);
		const FPolygonGroupID Group = Description.CreatePolygonGroup();
		SlotNames[Group] = TEXT("Bridge");
		auto AddQuad = [&](const FVector& First, const FVector& Second, const FVector& Third, const FVector& Fourth, const FVector& Normal)
		{
			const FVector Points[4] = { First, Second, Third, Fourth };
			const int32 Triangles[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
			for (int32 Winding = 0; Winding < 2; ++Winding)
			{
				for (int32 Triangle = 0; Triangle < 2; ++Triangle)
				{
					TArray<FVertexInstanceID> InstanceIds;
					for (int32 Index = 0; Index < 3; ++Index)
					{
						const FVector& Vertex = Points[Triangles[Triangle][Winding == 0 ? Index : 2 - Index]];
						const FVertexID VertexId = Description.CreateVertex();
						Positions[VertexId] = Vertex;
						const FVertexInstanceID Instance = Description.CreateVertexInstance(VertexId);
						Normals[Instance] = Winding == 0 ? Normal : -Normal;
						Uvs.Set(Instance, 0, FVector2D((Vertex.X + HalfLength) / 200.f, (Vertex.Y + HalfWidth) / 200.f));
						InstanceIds.Add(Instance);
					}
					Description.CreatePolygon(Group, InstanceIds);
				}
			}
		};
		const float TopZ = 0.f;
		const float BottomZ = -Thickness;
		AddQuad(FVector(-HalfLength, -HalfWidth, TopZ), FVector(-HalfLength, HalfWidth, TopZ), FVector(HalfLength, HalfWidth, TopZ),
			FVector(HalfLength, -HalfWidth, TopZ), FVector::UpVector);
		AddQuad(FVector(-HalfLength, -HalfWidth, BottomZ), FVector(HalfLength, -HalfWidth, BottomZ), FVector(HalfLength, -HalfWidth, TopZ),
			FVector(-HalfLength, -HalfWidth, TopZ), -FVector::RightVector);
		AddQuad(FVector(-HalfLength, HalfWidth, BottomZ), FVector(-HalfLength, HalfWidth, TopZ), FVector(HalfLength, HalfWidth, TopZ),
			FVector(HalfLength, HalfWidth, BottomZ), FVector::RightVector);
		Mesh->GetStaticMaterials().Reset();
		Mesh->GetStaticMaterials().Add(FStaticMaterial(Material, TEXT("Bridge"), TEXT("Bridge")));
		if (Mesh->GetNumSourceModels() == 0)
		{
			Mesh->AddSourceModel();
		}
		FStaticMeshSourceModel& SourceModel = Mesh->GetSourceModel(0);
		SourceModel.BuildSettings.bRecomputeNormals = false;
		SourceModel.BuildSettings.bRecomputeTangents = true;
		SourceModel.BuildSettings.bGenerateLightmapUVs = true;
		SourceModel.BuildSettings.SrcLightmapIndex = 0;
		SourceModel.BuildSettings.DstLightmapIndex = 1;
		Mesh->SetLightMapCoordinateIndex(1);
		Mesh->CreateMeshDescription(0, MoveTemp(Description));
		Mesh->CommitMeshDescription(0);
		Mesh->CreateBodySetup();
		UBodySetup* Body = Mesh->GetBodySetup();
		Body->Modify();
		Body->RemoveSimpleCollision();
		FKBoxElem Box(Length, Width, Thickness);
		Box.Center = FVector(0.f, 0.f, -Thickness * 0.5f);
		Body->AggGeom.BoxElems.Add(Box);
		Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		Body->InvalidatePhysicsData();
		Body->CreatePhysicsMeshes();
		Mesh->Build(true);
		Mesh->PostEditChange();
		Mesh->MarkPackageDirty();
		OutPath = PackageName;
		return Mesh;
	}
}

int32 UAEWArenaTools::RemoveDoubleRing()
{
	UWorld* World = RsEditorWorld();
	if (!World)
	{
		return -1;
	}
	const FScopedTransaction Transaction(LOCTEXT("RemoveDouble", "Remove Double Ring"));
	TArray<AActor*> ToRemove;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->Tags.Contains(RsDoublePartTag) || (RsIsRingClass(It->GetClass()) && It->Tags.Contains(RsRing2Tag)))
		{
			ToRemove.Add(*It);
		}
	}
	for (AActor* Actor : ToRemove)
	{
		if (RsIsRingClass(Actor->GetClass()) && Cast<UBlueprint>(Actor->GetClass()->ClassGeneratedBy) == nullptr)
		{
			RsRemoveShapeOn(World, Actor);
		}
		World->EditorDestroyActor(Actor, true);
	}
	if (ToRemove.Num() > 0)
	{
		UEditorLoadingAndSavingUtils::SavePackages({ World->GetOutermost() }, false);
		GEditor->RedrawLevelEditingViewports();
	}
	UE_LOG(LogAEWRingType, Log, TEXT("double ring removed: %d actors"), ToRemove.Num());
	return ToRemove.Num();
}

int32 UAEWArenaTools::MakeDoubleRing()
{
	UWorld* World = RsEditorWorld();
	TArray<AActor*> Rings = World ? RsAllRings(World) : TArray<AActor*>();
	if (Rings.Num() == 0)
	{
		RsReport(TEXT("Open an arena with a ring (BP_Ring) first."));
		return -1;
	}
	for (AActor* EachRing : Rings)
	{
		if (EachRing->Tags.Contains(RsRing2Tag))
		{
			RemoveDoubleRing();
			Rings = RsAllRings(World);
			break;
		}
	}
	AActor* Ring1 = Rings[0];
	if (FMath::Abs(Ring1->GetActorRotation().Pitch) + FMath::Abs(Ring1->GetActorRotation().Roll) > 1.f)
	{
		RsReport(TEXT("The ring is tilted. Level it before making a double ring."));
		return -1;
	}
	const UAEWArenaMakerSettings* Settings = GetDefault<UAEWArenaMakerSettings>();
	const FScopedTransaction Transaction(LOCTEXT("MakeDouble", "Make Double Ring"));
	const bool bWasShaped = Ring1->Tags.Contains(RsRingTypeTag) && Cast<UBlueprint>(Ring1->GetClass()->ClassGeneratedBy) == nullptr;
	int32 WasSides = 6;
	for (const FName& Tag : Ring1->Tags)
	{
		if (Tag.ToString().StartsWith(TEXT("AEWShapeSides=")))
		{
			WasSides = FCString::Atoi(*Tag.ToString().Mid(14));
		}
	}
	if (bWasShaped)
	{
		RsRemoveShapeOn(World, Ring1);
	}
	FRsSquareMat Mat;
	FString MatNote;
	RsReadSquareMat(Ring1, Mat, MatNote);
	const float SquareRopes = RsMeasureSquareRopes(Ring1);
	const float ApronHalf = Mat.HalfWidth > 100.f ? Mat.HalfWidth : SquareRopes + 64.f;
	const float BridgeLength = FMath::Max(0.f, Settings->DoubleRingBridgeLength);
	const float Distance = ApronHalf * 2.f + BridgeLength;
	const float DirectionYaw = Ring1->GetActorRotation().Yaw + Settings->DoubleRingDirection;
	const FVector Direction = FRotator(0.f, DirectionYaw, 0.f).Vector();

	FActorSpawnParameters Params;
	Params.OverrideLevel = Ring1->GetLevel();
	Params.Template = Ring1;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	FTransform Ring2Transform = Ring1->GetActorTransform();
	Ring2Transform.SetLocation(Ring1->GetActorLocation() + Direction * Distance);
	Ring1->GetLevel()->Modify();
	AActor* Ring2 = World->SpawnActor<AActor>(Ring1->GetClass(), Ring2Transform, Params);
	if (!Ring2)
	{
		RsReport(TEXT("Could not place the second ring."));
		return -1;
	}
	Ring2->SetActorTransform(Ring2Transform);
	Ring2->Tags.RemoveAll([](const FName& Tag) { return Tag.ToString().StartsWith(TEXT("AEWShape")); });
	Ring2->Tags.AddUnique(RsRing2Tag);
	Ring2->SetActorLabel(Ring1->GetActorLabel() + TEXT("_2"));
	Ring2->SetFolderPath(Ring1->GetFolderPath());

	FString BridgeNote = TEXT("no bridge (Bridge Length 0)");
	if (BridgeLength > 1.f)
	{
		const FString Folder = RsArenaFolder(World);
		const FString Arena = RsArenaName(World);
		const float Overlap = 30.f;
		UMaterialInterface* BridgeMat = Mat.Mesh ? Mat.Mesh->GetMaterial(Mat.Mesh->GetNumMaterials() > 1 ? 1 : 0) : nullptr;
		FString MeshPath;
		UStaticMesh* Mesh = RsBuildBridgeMesh(
			Folder, Arena, BridgeLength + Overlap * 2.f, FMath::Max(50.f, Settings->DoubleRingBridgeWidth), 20.f, BridgeMat, MeshPath);
		if (Mesh)
		{
			UEditorLoadingAndSavingUtils::SavePackages({ Mesh->GetOutermost() }, false);
			FActorSpawnParameters BridgeParams;
			BridgeParams.OverrideLevel = Ring1->GetLevel();
			BridgeParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const float MatTop = Mat.Mesh ? Mat.TopZ : 0.f;
			const FVector BridgeCentre = Ring1->GetActorLocation() + Direction * (Distance * 0.5f) + FVector(0.f, 0.f, MatTop);
			AStaticMeshActor* Bridge = World->SpawnActor<AStaticMeshActor>(
				AStaticMeshActor::StaticClass(), FTransform(FRotator(0.f, DirectionYaw, 0.f), BridgeCentre), BridgeParams);
			if (Bridge)
			{
				Bridge->GetStaticMeshComponent()->SetStaticMesh(Mesh);
				if (Mat.Mesh)
				{
					RsCopyCollision(Mat.Mesh, Bridge->GetStaticMeshComponent());
				}
				Bridge->Tags.Add(RsDoublePartTag);
				Bridge->SetActorLabel(TEXT("RingType_Bridge"));
				Bridge->SetFolderPath(TEXT("RingType"));
				Bridge->PostEditChange();
				BridgeNote = FString::Printf(
					TEXT("bridge %.0f x %.0f cm at apron height (%s)"), BridgeLength, Settings->DoubleRingBridgeWidth, *MeshPath);
			}
		}
	}

	FString ShapeNote;
	if (bWasShaped)
	{
		FString Ring1Message, Ring2Message;
		RsMakeShapeOn(World, Ring1, WasSides, Ring1Message);
		RsMakeShapeOn(World, Ring2, WasSides, Ring2Message);
		ShapeNote = FString::Printf(TEXT("\n- both rings made %d-sided again"), WasSides);
		RsQueueApplyLook();
	}
	UEditorLoadingAndSavingUtils::SavePackages({ World->GetOutermost() }, false);
	GEditor->RedrawLevelEditingViewports();
	RsReport(FString::Printf(
		TEXT("Double ring made.\n\n")
		TEXT("- second ring %s placed %.0f cm away (centre to centre)\n")
		TEXT("- %s%s\n\n")
		TEXT("Make Six-/Eight-Sided Ring now works on both rings. In game the Essentials mod lets wrestlers belong to whichever ring ")
		TEXT("they are in, and moves the referee to the ring with the action."),
		*Ring2->GetActorLabel(), Distance, *BridgeNote, *ShapeNote));
	return 1;
}

namespace
{
	bool RsIsBakedProperty(const FProperty* Property)
	{
		static const FName BakedProperties[] = {
			TEXT("RelativeLocation"), TEXT("RelativeRotation"), TEXT("RelativeScale3D"), TEXT("ComponentTags"), TEXT("bVisible"),
			TEXT("bHiddenInGame"), TEXT("StaticMesh"), TEXT("SkeletalMesh"), TEXT("OverrideMaterials"), TEXT("BoxExtent"),
			TEXT("CapsuleHalfHeight"), TEXT("CapsuleRadius"), TEXT("SphereRadius"), TEXT("ChildActorClass"), TEXT("CastShadow"),
			TEXT("Mobility"), TEXT("bIsEditorOnly")
		};
		for (const FName& BakedName : BakedProperties)
		{
			if (Property->GetFName() == BakedName)
			{
				return true;
			}
		}
		return false;
	}

	void RsKeepOnlyAssetMaterials(UMeshComponent* Mesh)
	{
		for (int32 Slot = 0; Slot < Mesh->OverrideMaterials.Num(); ++Slot)
		{
			UMaterialInterface* Material = RsUnwrapPreview(Mesh->OverrideMaterials[Slot]);
			while (Material && !Material->IsAsset())
			{
				UMaterialInstance* Instance = Cast<UMaterialInstance>(Material);
				Material = Instance ? Instance->Parent : nullptr;
			}
			Mesh->OverrideMaterials[Slot] = Material;
		}
	}

	bool RsDiffersFromTemplate(UActorComponent* Component, UActorComponent* Template)
	{
		if (!Template || Template->GetClass() != Component->GetClass())
		{
			return true;
		}
		for (TFieldIterator<FProperty> It(Component->GetClass()); It; ++It)
		{
			if (RsIsBakedProperty(*It) && !It->Identical_InContainer(Component, Template))
			{
				return true;
			}
		}
		const UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component);
		const UPrimitiveComponent* TemplatePrimitive = Cast<UPrimitiveComponent>(Template);
		return Primitive && TemplatePrimitive
			&& (Primitive->GetCollisionEnabled() != TemplatePrimitive->GetCollisionEnabled()
				|| Primitive->GetCollisionProfileName() != TemplatePrimitive->GetCollisionProfileName());
	}

	void RsBakeInto(UActorComponent* Component, UActorComponent* Template)
	{
		Template->Modify();
		for (TFieldIterator<FProperty> It(Component->GetClass()); It; ++It)
		{
			if (RsIsBakedProperty(*It) && Template->GetClass()->IsChildOf(It->GetOwnerClass()))
			{
				It->CopyCompleteValue_InContainer(Template, Component);
			}
		}
		const UPrimitiveComponent* Primitive = Cast<UPrimitiveComponent>(Component);
		UPrimitiveComponent* TemplatePrimitive = Cast<UPrimitiveComponent>(Template);
		if (Primitive && TemplatePrimitive)
		{
			RsCopyCollision(Primitive, TemplatePrimitive);
		}
		if (UMeshComponent* TemplateMesh = Cast<UMeshComponent>(Template))
		{
			RsKeepOnlyAssetMaterials(TemplateMesh);
		}
		const UChildActorComponent* ChildActor = Cast<UChildActorComponent>(Component);
		UChildActorComponent* TemplateChildActor = Cast<UChildActorComponent>(Template);
		if (ChildActor && TemplateChildActor && ChildActor->GetChildActorClass())
		{
			TemplateChildActor->SetChildActorClass(ChildActor->GetChildActorClass());
		}
	}

	int32 RsClearRingBlueprintGraphs(UBlueprint* Blueprint)
	{
		int32 Removed = 0;
		for (UEdGraph* Graph : Blueprint->UbergraphPages)
		{
			if (!Graph)
			{
				continue;
			}
			TArray<UEdGraphNode*> Nodes = Graph->Nodes;
			for (UEdGraphNode* Node : Nodes)
			{
				if (Node)
				{
					FBlueprintEditorUtils::RemoveNode(Blueprint, Node, true);
					++Removed;
				}
			}
		}
		return Removed;
	}

	void RsCopyRingTagsToDefaults(UBlueprint* Blueprint, const TArray<FName>& RingTags)
	{
		AActor* Defaults = Blueprint->GeneratedClass ? Cast<AActor>(Blueprint->GeneratedClass->GetDefaultObject()) : nullptr;
		if (!Defaults)
		{
			return;
		}
		Defaults->Modify();
		Defaults->Tags.RemoveAll([](const FName& Tag) { return Tag.ToString().StartsWith(TEXT("AEWShape")); });
		for (const FName& Tag : RingTags)
		{
			if (Tag.ToString().StartsWith(TEXT("AEWShape")) && Tag != FName(TEXT("AEWRing2")))
			{
				Defaults->Tags.AddUnique(Tag);
			}
		}
		Blueprint->MarkPackageDirty();
	}

	USCS_Node* RsFindInheritedNode(UClass* Class, FName Name)
	{
		for (; Class; Class = Class->GetSuperClass())
		{
			UBlueprintGeneratedClass* Generated = Cast<UBlueprintGeneratedClass>(Class);
			if (Generated && Generated->SimpleConstructionScript)
			{
				if (USCS_Node* Node = Generated->SimpleConstructionScript->FindSCSNode(Name))
				{
					return Node;
				}
			}
		}
		return nullptr;
	}

	UBlueprint* RsBakeRingBlueprint(AActor* Ring, const FString& PackageName, const FString& AssetName, int32& OutOverridden,
		int32& OutAdded, FString& OutError)
	{
		UClass* ParentClass = Ring->GetClass();
		UPackage* Package = CreatePackage(*PackageName);
		UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(ParentClass, Package, FName(*AssetName), BPTYPE_Normal,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(), FName(TEXT("AEWArenaTools")));
		if (!Blueprint || !Blueprint->SimpleConstructionScript)
		{
			OutError = FString::Printf(TEXT("could not make a Blueprint with %s as its parent"), *ParentClass->GetName());
			return nullptr;
		}
		FAssetRegistryModule::AssetCreated(Blueprint);
		RsClearRingBlueprintGraphs(Blueprint);
		USimpleConstructionScript* Construction = Blueprint->SimpleConstructionScript;
		UInheritableComponentHandler* Inherited = Blueprint->GetInheritableComponentHandler(true);
		TInlineComponentArray<UActorComponent*> Components(Ring);
		TMap<UActorComponent*, USCS_Node*> NewNodes;
		for (UActorComponent* Component : Components)
		{
			if (Component->CreationMethod == EComponentCreationMethod::SimpleConstructionScript)
			{
				USCS_Node* ParentNode = RsFindInheritedNode(ParentClass, Component->GetFName());
				if (!ParentNode || !RsDiffersFromTemplate(Component, Cast<UActorComponent>(Component->GetArchetype())))
				{
					continue;
				}
				if (UActorComponent* Template = Inherited->CreateOverridenComponentTemplate(FComponentKey(ParentNode)))
				{
					RsBakeInto(Component, Template);
					++OutOverridden;
				}
			}
			else if (Component->CreationMethod == EComponentCreationMethod::Instance)
			{
				USCS_Node* Node = Construction->CreateNode(Component->GetClass(), Component->GetFName());
				if (Node && Node->ComponentTemplate)
				{
					RsBakeInto(Component, Node->ComponentTemplate);
					NewNodes.Add(Component, Node);
				}
			}
		}
		for (const TPair<UActorComponent*, USCS_Node*>& Entry : NewNodes)
		{
			USceneComponent* Scene = Cast<USceneComponent>(Entry.Key);
			USceneComponent* Parent = Scene ? Scene->GetAttachParent() : nullptr;
			if (USCS_Node** NewParent = Parent ? NewNodes.Find(Parent) : nullptr)
			{
				(*NewParent)->AddChildNode(Entry.Value);
				++OutAdded;
				continue;
			}
			if (USCS_Node* InheritedParent = Parent ? RsFindInheritedNode(ParentClass, Parent->GetFName()) : nullptr)
			{
				Entry.Value->SetParent(InheritedParent);
			}
			Construction->AddNode(Entry.Value);
			++OutAdded;
		}
		const TArray<FName> RingTags = Ring->Tags;
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		RsCopyRingTagsToDefaults(Blueprint, RingTags);
		UEditorLoadingAndSavingUtils::SavePackages({ Package }, false);
		return Blueprint;
	}
}

namespace
{
	AActor* RsReplaceRingActor(UWorld* World, AActor* Ring, UClass* NewClass)
	{
		FActorSpawnParameters Params;
		Params.OverrideLevel = Ring->GetLevel();
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* NewRing = World->SpawnActor<AActor>(NewClass, Ring->GetActorTransform(), Params);
		if (!NewRing)
		{
			return nullptr;
		}
		const FString OldName = Ring->GetName();
		const FString OldLabel = Ring->GetActorLabel();
		NewRing->Tags = Ring->Tags;
		NewRing->SetFolderPath(Ring->GetFolderPath());
		Ring->Modify();
		Ring->Rename(*MakeUniqueObjectName(Ring->GetOuter(), Ring->GetClass(), FName(*(OldName + TEXT("_Replaced")))).ToString());
		World->EditorDestroyActor(Ring, true);
		NewRing->Rename(*OldName);
		NewRing->SetActorLabel(OldLabel);
		RsRefreshRopeCables(NewRing);
		return NewRing;
	}

	bool RsSyncRingBlueprint(UWorld* World, AActor*& Ring, FString& OutNote)
	{
		UBlueprint* Blueprint = Cast<UBlueprint>(Ring->GetClass()->ClassGeneratedBy);
		if (!Blueprint || !Blueprint->SimpleConstructionScript)
		{
			RsNodesToRemove.Reset();
			return false;
		}
		Blueprint->Modify();
		RsClearRingBlueprintGraphs(Blueprint);
		USimpleConstructionScript* Construction = Blueprint->SimpleConstructionScript;
		UInheritableComponentHandler* Inherited = Blueprint->GetInheritableComponentHandler(true);
		UClass* ParentClass = Blueprint->ParentClass;
		int32 Updated = 0;
		int32 Added = 0;
		int32 Removed = 0;
		TInlineComponentArray<UActorComponent*> Components(Ring);
		TMap<UActorComponent*, USCS_Node*> NewNodes;
		for (UActorComponent* Component : Components)
		{
			const FName Name = Component->GetFName();
			if (Component->CreationMethod == EComponentCreationMethod::SimpleConstructionScript)
			{
				if (USCS_Node* Own = Construction->FindSCSNode(Name))
				{
					if (!RsNodesToRemove.Contains(Name) && RsDiffersFromTemplate(Component, Own->ComponentTemplate))
					{
						RsBakeInto(Component, Own->ComponentTemplate);
						++Updated;
					}
					continue;
				}
				USCS_Node* ParentNode = RsFindInheritedNode(ParentClass, Name);
				if (!ParentNode)
				{
					continue;
				}
				const FComponentKey Key(ParentNode);
				UActorComponent* Template = Inherited->GetOverridenComponentTemplate(Key);
				if (!Template && RsDiffersFromTemplate(Component, Cast<UActorComponent>(Component->GetArchetype())))
				{
					Template = Inherited->CreateOverridenComponentTemplate(Key);
				}
				if (Template && RsDiffersFromTemplate(Component, Template))
				{
					RsBakeInto(Component, Template);
					++Updated;
				}
			}
			else if (Component->CreationMethod == EComponentCreationMethod::Instance)
			{
				USCS_Node* Node = Construction->CreateNode(Component->GetClass(), Name);
				if (Node && Node->ComponentTemplate)
				{
					RsBakeInto(Component, Node->ComponentTemplate);
					NewNodes.Add(Component, Node);
				}
			}
		}
		for (const TPair<UActorComponent*, USCS_Node*>& Entry : NewNodes)
		{
			USceneComponent* Scene = Cast<USceneComponent>(Entry.Key);
			USceneComponent* Parent = Scene ? Scene->GetAttachParent() : nullptr;
			USCS_Node** NewParent = Parent ? NewNodes.Find(Parent) : nullptr;
			USCS_Node* OwnParent = Parent && !NewParent ? Construction->FindSCSNode(Parent->GetFName()) : nullptr;
			if (NewParent)
			{
				(*NewParent)->AddChildNode(Entry.Value);
			}
			else if (OwnParent && !RsNodesToRemove.Contains(OwnParent->GetVariableName()))
			{
				OwnParent->AddChildNode(Entry.Value);
			}
			else
			{
				if (USCS_Node* InheritedParent = Parent ? RsFindInheritedNode(ParentClass, Parent->GetFName()) : nullptr)
				{
					Entry.Value->SetParent(InheritedParent);
				}
				Construction->AddNode(Entry.Value);
			}
			++Added;
		}
		for (const FName& Name : RsNodesToRemove)
		{
			if (USCS_Node* Node = Construction->FindSCSNode(Name))
			{
				Construction->RemoveNodeAndPromoteChildren(Node);
				++Removed;
			}
		}
		RsNodesToRemove.Reset();
		const TArray<FName> RingTags = Ring->Tags;
		const FName RingName = Ring->GetFName();
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		RsCopyRingTagsToDefaults(Blueprint, RingTags);
		UEditorLoadingAndSavingUtils::SavePackages({ Blueprint->GetOutermost() }, false);
		Ring = RsFindRingByName(World, RingName);
		if (!Ring)
		{
			OutNote = FString::Printf(TEXT("Saved into the ring Blueprint %s, but the placed ring was not found after compiling."),
				*Blueprint->GetName());
			UE_LOG(LogAEWRingType, Warning, TEXT("%s"), *OutNote);
			return true;
		}
		Ring->Tags = RingTags;
		if (AActor* NewRing = RsReplaceRingActor(World, Ring, Blueprint->GeneratedClass))
		{
			Ring = NewRing;
		}
		OutNote = FString::Printf(TEXT("Saved into the ring Blueprint %s: %d parts changed, %d added, %d removed."), *Blueprint->GetName(),
			Updated, Added, Removed);
		UE_LOG(LogAEWRingType, Log, TEXT("%s"), *OutNote);
		return true;
	}
}

namespace
{
	bool RsEnsureSquarePreview(UWorld* World, AActor* Ring, FString& OutNote)
	{
		if (Ring->Tags.Contains(RsRingTypeTag))
		{
			return false;
		}
		FRsSquareMat Mat;
		if (!RsReadSquareMat(Ring, Mat, OutNote))
		{
			return false;
		}
		const float SquareRopes = RsMeasureSquareRopes(Ring);
		const FRsShapeMap Map = RsMakeShapeMap(SquareRopes, SquareRopes, 0.f, 4);
		const FString Folder = RsArenaFolder(World);
		const FString Arena = RsArenaName(World);
		TInlineComponentArray<UStaticMeshComponent*> Meshes(Ring);
		for (UStaticMeshComponent* Existing : Meshes)
		{
			if (Existing->ComponentTags.Contains(RsSquarePreviewTag) && Existing->GetStaticMesh())
			{
				FString MeshPath;
				if (UStaticMesh* Rebuilt = RsBuildShapeMatMesh(Folder, Arena + TEXT("_Square"), Map, Mat, MeshPath))
				{
					UEditorLoadingAndSavingUtils::SavePackages({ Rebuilt->GetOutermost() }, false);
					Existing->MarkRenderStateDirty();
					OutNote = FString::Printf(TEXT("square mat preview %s rebuilt to fit the square mat"), *MeshPath);
					return true;
				}
				return false;
			}
		}
		RsRemoveSquarePreview(Ring);
		RsNodesToRemove.Reset();
		FString MeshPath;
		UStaticMesh* Mesh = RsBuildShapeMatMesh(Folder, Arena + TEXT("_Square"), Map, Mat, MeshPath);
		if (!Mesh)
		{
			OutNote = TEXT("could not build the square mat preview mesh");
			return false;
		}
		Ring->Modify();
		UStaticMeshComponent* Preview = Cast<UStaticMeshComponent>(RsAddInstanceComponent(
			Ring, UStaticMeshComponent::StaticClass(), TEXT("ShapeMat"), Ring->GetRootComponent(), FTransform::Identity));
		Preview->SetStaticMesh(Mesh);
		Preview->SetMobility(Ring->GetRootComponent()->Mobility);
		Preview->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Preview->bIsEditorOnly = true;
		Preview->ComponentTags.Add(RsSquarePreviewTag);
		Preview->ComponentTags.Add(RsPartTag);
		FString PreviewNote;
		if (UMaterialInstanceConstant* PreviewMaterial = RsMakePreviewInstance(Folder, Arena, Mat.Mesh->GetMaterial(0), PreviewNote))
		{
			Preview->SetMaterial(0, PreviewMaterial);
			Preview->SetMaterial(1, PreviewMaterial);
		}
		RsFinishInstanceComponent(Ring, Preview);
		UEditorLoadingAndSavingUtils::SavePackages({ Mesh->GetOutermost() }, false);
		Ring->Tags.AddUnique(RsLookSquareTag);
		RsEnsureLook(World, Ring, Folder);
		Ring->MarkPackageDirty();
		OutNote = FString::Printf(TEXT("square mat preview %s (editor only; in game the mod puts the look's mat material on the real mat)"),
			*MeshPath);
		return true;
	}
}

int32 UAEWArenaTools::MakeRingBlueprint()
{
	UWorld* World = RsEditorWorld();
	TArray<AActor*> Rings = World ? RsAllRings(World) : TArray<AActor*>();
	if (Rings.Num() == 0)
	{
		RsReport(TEXT("No ring (BP_Ring) found in the open level."));
		return 0;
	}
	const FString Folder = RsArenaFolder(World);
	const FString Arena = RsArenaName(World);
	FScopedTransaction Transaction(LOCTEXT("MakeRingBlueprint", "Make Ring Blueprint"));
	TArray<FString> Lines;
	UBlueprint* FirstBlueprint = nullptr;
	int32 Made = 0;
	for (int32 RingIndex = 0; RingIndex < Rings.Num(); ++RingIndex)
	{
		AActor* Ring = Rings[RingIndex];
		if (UBlueprint* Existing = Cast<UBlueprint>(Ring->GetClass()->ClassGeneratedBy))
		{
			if (RsClearRingBlueprintGraphs(Existing) > 0)
			{
				FKismetEditorUtilities::CompileBlueprint(Existing);
				UEditorLoadingAndSavingUtils::SavePackages({ Existing->GetOutermost() }, false);
				Lines.Add(FString::Printf(TEXT("%s: removed the default event nodes (they replaced the ring's own BeginPlay)"), *Existing->GetName()));
			}
			Lines.Add(FString::Printf(TEXT("%s already uses %s - edit that Blueprint"), *Ring->GetActorLabel(), *Existing->GetName()));
			FirstBlueprint = FirstBlueprint ? FirstBlueprint : Existing;
			continue;
		}
		FString AssetName = FString::Printf(TEXT("BP_Ring_%s%s"), *Arena, RingIndex == 0 ? TEXT("") : *FString::Printf(TEXT("_%d"), RingIndex + 1));
		FString PackageName = Folder / TEXT("RingType") / AssetName;
		for (int32 Suffix = 2; FPackageName::DoesPackageExist(PackageName) || FindPackage(nullptr, *PackageName); ++Suffix)
		{
			AssetName = FString::Printf(TEXT("BP_Ring_%s_v%d"), *Arena, Suffix);
			PackageName = Folder / TEXT("RingType") / AssetName;
		}
		int32 Overridden = 0;
		int32 Added = 0;
		FString Error;
		UBlueprint* Blueprint = RsBakeRingBlueprint(Ring, PackageName, AssetName, Overridden, Added, Error);
		if (!Blueprint || !Blueprint->GeneratedClass)
		{
			Lines.Add(FString::Printf(TEXT("%s: %s"), *Ring->GetActorLabel(), *Error));
			continue;
		}
		const FString OldLabel = Ring->GetActorLabel();
		AActor* NewRing = RsReplaceRingActor(World, Ring, Blueprint->GeneratedClass);
		if (!NewRing)
		{
			Lines.Add(FString::Printf(TEXT("%s: Blueprint %s made, but placing it failed - the old ring was kept"), *OldLabel, *AssetName));
			continue;
		}
		Lines.Add(FString::Printf(TEXT("%s -> %s (%d changed parts, %d added parts baked in)"), *OldLabel, *AssetName, Overridden, Added));
		FirstBlueprint = FirstBlueprint ? FirstBlueprint : Blueprint;
		++Made;
	}
	World->MarkPackageDirty();
	GEditor->RedrawLevelEditingViewports();
	RsReport(TEXT("Ring Blueprint:\n- ") + FString::Join(Lines, TEXT("\n- "))
		+ TEXT("\n\nThe ring's current layout (including a 3/6/8-sided shape) is now in the Blueprint. Open it to move, resize or restyle ")
		  TEXT("single parts in its viewport; changes apply to the ring in this arena. Inherited parts can be hidden but not deleted. ")
		  TEXT("Save the map, and cook the Blueprint with the arena."));
	if (FirstBlueprint && GEditor && !RsReportSink)
	{
		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(FirstBlueprint);
	}
	return Made;
}

namespace
{
	AActor* RsBakeSetRing(UWorld* World, AActor* Ring, const FString& Folder, const FString& Arena, int32 Variant, TArray<FString>& Lines)
	{
		FString AssetName = FString::Printf(TEXT("BP_Ring_%s_%dSides"), *Arena, Variant);
		FString PackageName = Folder / TEXT("RingType") / AssetName;
		for (int32 Suffix = 2; FPackageName::DoesPackageExist(PackageName) || FindPackage(nullptr, *PackageName); ++Suffix)
		{
			AssetName = FString::Printf(TEXT("BP_Ring_%s_%dSides_v%d"), *Arena, Variant, Suffix);
			PackageName = Folder / TEXT("RingType") / AssetName;
		}
		int32 Overridden = 0;
		int32 Added = 0;
		FString Error;
		UBlueprint* Blueprint = RsBakeRingBlueprint(Ring, PackageName, AssetName, Overridden, Added, Error);
		if (!Blueprint || !Blueprint->GeneratedClass)
		{
			Lines.Add(FString::Printf(TEXT("%d sides: Blueprint not made (%s)"), Variant, *Error));
			return Ring;
		}
		AActor* NewRing = RsReplaceRingActor(World, Ring, Blueprint->GeneratedClass);
		Lines.Add(FString::Printf(TEXT("%d sides: %s (%d changed parts, %d added)"), Variant, *AssetName, Overridden, Added));
		return NewRing ? NewRing : Ring;
	}

	UClass* RsPlainRingClass(const AActor* Ring)
	{
		UClass* Plain = Ring->GetClass();
		while (Plain && Cast<UBlueprint>(Plain->ClassGeneratedBy))
		{
			Plain = Plain->GetSuperClass();
		}
		return Plain;
	}

	AActor* RsFinishSetRing(UWorld* World, AActor* Ring, int32 Variant, const FString& Folder, const FString& Arena, TArray<FString>& Lines)
	{
		Ring->Modify();
		Ring->Tags.AddUnique(RsRingSetTag);
		Ring->Tags.AddUnique(FName(*FString::Printf(TEXT("%s%d"), RsVariantPrefix, Variant)));
		Ring->SetActorLabel(FString::Printf(TEXT("Ring_%dSides"), Variant));
		if (Variant == 4)
		{
			Ring->Tags.AddUnique(RsEditingTag);
			FString Note;
			RsEnsureSquarePreview(World, Ring, Note);
		}
		else
		{
			FString Message;
			if (RsMakeShapeOn(World, Ring, Variant, Message) <= 0)
			{
				Lines.Add(FString::Printf(TEXT("%d sides: shaping failed"), Variant));
			}
		}
		RsEnsureLook(World, Ring, Folder);
		return RsBakeSetRing(World, Ring, Folder, Arena, Variant, Lines);
	}

	void RsCopyLook(AActor* From, AActor* To)
	{
		if (!From || !To || From == To || From->GetClass() != To->GetClass())
		{
			return;
		}
		To->Modify();
		for (TFieldIterator<FProperty> It(From->GetClass(), EFieldIteratorFlags::ExcludeSuper); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_Edit) && !It->HasAnyPropertyFlags(CPF_Transient) && It->GetFName() != FName(TEXT("RingSides")))
			{
				It->CopyCompleteValue_InContainer(To, From);
			}
		}
	}

	int32 RsAddThreeSidedRing(UWorld* World, TArray<FString>& Lines)
	{
		AActor* Square = nullptr;
		for (AActor* Ring : RsRingSet(World))
		{
			const int32 Variant = RsRingVariant(Ring);
			if (Variant == RsTriangleSides)
			{
				Lines.Add(TEXT("this arena already has its 3, 4, 6 and 8 sided rings"));
				return 0;
			}
			Square = Variant == 4 ? Ring : Square;
		}
		UClass* Plain = Square ? RsPlainRingClass(Square) : nullptr;
		if (!Plain)
		{
			Lines.Add(TEXT("3 sides: not added, the 4 sided ring it is made from is missing"));
			return 0;
		}
		const FScopedTransaction Transaction(LOCTEXT("AddThreeSided", "Add 3-Sided Ring"));
		FActorSpawnParameters Params;
		Params.OverrideLevel = Square->GetLevel();
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Ring = World->SpawnActor<AActor>(Plain, Square->GetActorTransform(), Params);
		if (!Ring)
		{
			Lines.Add(TEXT("3 sides: the ring could not be placed"));
			return 0;
		}
		RsGivePartClasses(Ring, RsReadPartClasses(Square));
		Ring->Tags = Square->Tags;
		Ring->Tags.RemoveAll([](const FName& Tag)
		{
			const FString Text = Tag.ToString();
			return Tag == RsEditingTag || Text.StartsWith(RsVariantPrefix) || Text.StartsWith(TEXT("AEWShape"));
		});
		Ring->SetFolderPath(Square->GetFolderPath());
		const FString Folder = RsArenaFolder(World);
		const FString Arena = RsArenaName(World);
		const bool bNewLook = RsLookSides(RsFindLookFor(World, RsTriangleSides)) != RsTriangleSides;
		RsFinishSetRing(World, Ring, RsTriangleSides, Folder, Arena, Lines);
		AActor* SquareLook = RsFindLookFor(World, 4);
		if (bNewLook && RsLookSides(SquareLook) == 4)
		{
			RsCopyLook(SquareLook, RsFindLookFor(World, RsTriangleSides));
		}
		World->MarkPackageDirty();
		RsSetHiddenState.Reset();
		RsUpdateRingSetVisibility(World, true);
		GEditor->RedrawLevelEditingViewports();
		return 1;
	}

	int32 RsCreateRingSet(UWorld* World, TArray<FString>& Lines)
	{
		if (!World)
		{
			return 0;
		}
		if (RsRingSet(World).Num() > 0)
		{
			return RsAddThreeSidedRing(World, Lines);
		}
		TArray<AActor*> Rings = RsAllRingActors(World);
		if (Rings.Num() == 0)
		{
			Lines.Add(TEXT("no ring (BP_Ring) in this arena"));
			return 0;
		}
		for (AActor* Ring : Rings)
		{
			if (Ring->Tags.Contains(RsRing2Tag))
			{
				UAEWArenaTools::RemoveDoubleRing();
				Lines.Add(TEXT("second ring removed (double rings and the ring set don't mix)"));
				break;
			}
		}
		AActor* Main = RsAllRingActors(World)[0];
		const FName MainName = Main->GetFName();
		if (Main->Tags.Contains(RsRingTypeTag))
		{
			RsRemoveShapeOn(World, Main);
		}
		RsRemoveSquarePreview(Main);
		const TMap<FName, UClass*> PartClasses = RsReadPartClasses(Main);
		RsNodesToRemove.Reset();
		if (Cast<UBlueprint>(Main->GetClass()->ClassGeneratedBy))
		{
			if (UClass* Plain = RsPlainRingClass(Main))
			{
				if (AActor* Replaced = RsReplaceRingActor(World, Main, Plain))
				{
					Main = Replaced;
				}
			}
		}
		RsGivePartClasses(Main, PartClasses);
		Main->Tags.RemoveAll([](const FName& Tag) { return Tag.ToString().StartsWith(TEXT("AEWShape")); });
		const FString Folder = RsArenaFolder(World);
		const FString Arena = RsArenaName(World);
		const FScopedTransaction Transaction(LOCTEXT("RingSet", "Make Ring Set"));
		TMap<int32, AActor*> ByVariant;
		ByVariant.Add(4, Main);
		for (int32 Variant : { 3, 6, 8 })
		{
			FActorSpawnParameters Params;
			Params.Template = Main;
			Params.OverrideLevel = Main->GetLevel();
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* Copy = World->SpawnActor<AActor>(Main->GetClass(), Main->GetActorTransform(), Params);
			if (!Copy)
			{
				Lines.Add(FString::Printf(TEXT("%d sides: the ring copy could not be placed"), Variant));
				continue;
			}
			RsGivePartClasses(Copy, PartClasses);
			Copy->Tags = Main->Tags;
			Copy->SetFolderPath(Main->GetFolderPath());
			ByVariant.Add(Variant, Copy);
		}
		int32 Made = 0;
		for (TPair<int32, AActor*>& Entry : ByVariant)
		{
			Entry.Value = RsFinishSetRing(World, Entry.Value, Entry.Key, Folder, Arena, Lines);
			++Made;
		}
		World->MarkPackageDirty();
		RsSetHiddenState.Reset();
		RsUpdateRingSetVisibility(World, true);
		GEditor->RedrawLevelEditingViewports();
		return Made;
	}

	void RsSetEditingVariant(UWorld* World, int32 Variant)
	{
		for (AActor* Ring : RsRingSet(World))
		{
			const bool bEditing = RsRingVariant(Ring) == Variant;
			if (bEditing != Ring->Tags.Contains(RsEditingTag))
			{
				Ring->Modify();
				if (bEditing)
				{
					Ring->Tags.AddUnique(RsEditingTag);
				}
				else
				{
					Ring->Tags.Remove(RsEditingTag);
				}
			}
		}
		if (GEditor)
		{
			GEditor->SelectNone(true, true);
		}
		RsUpdateRingSetVisibility(World, true);
	}

	void RsSetArenaNoRing(UWorld* World, bool bNoRing)
	{
		TArray<AActor*> Targets = RsRingSet(World);
		if (Targets.Num() == 0)
		{
			Targets = RsAllRingActors(World);
		}
		for (AActor* Ring : Targets)
		{
			if (bNoRing != Ring->Tags.Contains(RsArenaNoRingTag))
			{
				Ring->Modify();
				if (bNoRing)
				{
					Ring->Tags.AddUnique(RsArenaNoRingTag);
				}
				else
				{
					Ring->Tags.Remove(RsArenaNoRingTag);
				}
			}
		}
		RsUpdateRingSetVisibility(World, true);
	}
}

namespace
{
	void RsClearRingSet(UWorld* World)
	{
		AActor* Keep = nullptr;
		TArray<AActor*> Set = RsRingSet(World);
		for (AActor* Ring : Set)
		{
			if (RsRingVariant(Ring) == 4 && !Keep)
			{
				Keep = Ring;
			}
		}
		Keep = Keep ? Keep : (Set.Num() > 0 ? Set[0] : nullptr);
		for (AActor* Ring : Set)
		{
			if (Ring == Keep)
			{
				continue;
			}
			const FName WallTag(*(TEXT("AEWShapeWallOf_") + Ring->GetName()));
			TArray<AActor*> Walls;
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				if (It->Tags.Contains(WallTag))
				{
					Walls.Add(*It);
				}
			}
			for (AActor* Wall : Walls)
			{
				World->EditorDestroyActor(Wall, true);
			}
			World->EditorDestroyActor(Ring, true);
		}
		if (Keep)
		{
			Keep->Modify();
			Keep->Tags.RemoveAll([](const FName& Tag)
			{
				const FString Text = Tag.ToString();
				return Tag == RsRingSetTag || Tag == RsEditingTag || Text.StartsWith(RsVariantPrefix);
			});
			Keep->SetIsTemporarilyHiddenInEditor(false);
		}
		RsSetHiddenState.Reset();
	}
}

namespace
{
	const FName RsCageTag(TEXT("AEWShapeCage"));
	const FName RsCagePartTag(TEXT("AEWShapeCagePart"));
	const TCHAR* RsCageOrigPrefix = TEXT("AEWCageOrig=");
	const TCHAR* RsCageParamsPrefix = TEXT("AEWShapeCageParams=");

	void RsRemoveCageParts(AActor* Ring)
	{
		Ring->Modify();
		TInlineComponentArray<UActorComponent*> AllComponents(Ring);
		for (UActorComponent* Component : AllComponents)
		{
			if (Component->CreationMethod == EComponentCreationMethod::SimpleConstructionScript && Component->ComponentTags.Contains(RsCagePartTag))
			{
				RsNodesToRemove.Add(Component->GetFName());
			}
		}
		TArray<UActorComponent*> InstanceComponents = Ring->GetInstanceComponents();
		for (UActorComponent* Component : InstanceComponents)
		{
			if (Component && Component->ComponentTags.Contains(RsCagePartTag))
			{
				Component->Modify();
				Ring->RemoveInstanceComponent(Component);
				Component->DestroyComponent();
			}
		}
	}

	void RsRestoreCageBarriers(AActor* Ring)
	{
		TInlineComponentArray<USceneComponent*> Components(Ring);
		for (USceneComponent* Component : Components)
		{
			for (int32 TagIndex = Component->ComponentTags.Num() - 1; TagIndex >= 0; --TagIndex)
			{
				const FString Tag = Component->ComponentTags[TagIndex].ToString();
				if (!Tag.StartsWith(RsCageOrigPrefix))
				{
					continue;
				}
				TArray<FString> Values;
				Tag.Mid(FCString::Strlen(RsCageOrigPrefix)).ParseIntoArray(Values, TEXT(","));
				if (Values.Num() == 3)
				{
					Component->Modify();
					Component->SetWorldLocation(Ring->GetActorTransform().TransformPosition(
						FVector(FCString::Atof(*Values[0]), FCString::Atof(*Values[1]), FCString::Atof(*Values[2]))));
				}
				Component->ComponentTags.RemoveAt(TagIndex);
			}
		}
	}

	UStaticMeshComponent* RsAddCagePiece(AActor* Ring, const FString& Name, UStaticMesh* Mesh, UMaterialInterface* Material,
		const FVector& Location, float Yaw, const FVector& Scale)
	{
		const FTransform Local(FRotator(0.f, Yaw, 0.f), Location, Scale);
		UStaticMeshComponent* Piece = Cast<UStaticMeshComponent>(RsAddInstanceComponent(Ring, UStaticMeshComponent::StaticClass(), Name, nullptr, Local));
		Piece->ComponentTags.AddUnique(RsCagePartTag);
		Piece->SetStaticMesh(Mesh);
		Piece->SetMaterial(0, Material);
		Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Piece->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		Piece->SetGenerateOverlapEvents(false);
		Piece->SetMobility(EComponentMobility::Movable);
		RsFinishInstanceComponent(Ring, Piece);
		return Piece;
	}

	FString RsRemoveCage(AActor* Ring)
	{
		RsRemoveCageParts(Ring);
		RsRestoreCageBarriers(Ring);
		Ring->Tags.RemoveAll([](const FName& Tag) { return Tag == RsCageTag || Tag.ToString().StartsWith(RsCageParamsPrefix); });
		Ring->MarkPackageDirty();
		return TEXT("old drawn cage removed (MMA OCTAGON now uses the octagon model)");
	}

	// Older versions built a drawn cage into the 8-sided ring. MMA OCTAGON now
	// uses the Stadium Stampede octagon model in game, so any old cage goes.
	FString RsRefreshCage(UWorld* World, AActor*& Ring, AActor* Look)
	{
		if (!Ring || !Ring->Tags.Contains(RsCageTag))
		{
			return FString();
		}
		FString Note = RsRemoveCage(Ring);
		FString SyncNote;
		RsSyncRingBlueprint(World, Ring, SyncNote);
		return Note;
	}
}

FString UAEWArenaTools::RingPresetFolder()
{
	return TEXT("/Game/GameData/Levels/RingType/Presets");
}

TArray<UObject*> UAEWArenaTools::RingPresetsOf(const FString& Level)
{
	TArray<UObject*> Presets;
	for (const TCHAR* Suffix : { TEXT(""), TEXT("_3"), TEXT("_4"), TEXT("_6"), TEXT("_8") })
	{
		const FString Name = TEXT("RSP_") + Level + Suffix;
		const FString Package = RingPresetFolder() / Name;
		if (UBlueprint* Preset = LoadObject<UBlueprint>(nullptr, *(Package + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			Presets.Add(Preset);
		}
	}
	return Presets;
}

int32 UAEWArenaTools::LabelFolder(const FString& Folder, const FString& LabelName)
{
	const FString LabelPackage = Folder / LabelName;
	const int32 Chunk = AEWPackaging::ChunkForLabel(LabelPackage);
	TArray<UPackage*> ToSave;
	TArray<FString> PackagingLog;
	const bool bLabelled = AEWPackaging::UpdateLabel(LabelPackage, Chunk, {}, true, false, ToSave, &PackagingLog) != nullptr;
	for (const FString& Line : PackagingLog)
	{
		UE_LOG(LogAEWRingType, Log, TEXT("%s"), *Line);
	}
	if (!bLabelled)
	{
		return -1;
	}
	UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
	return Chunk;
}

int32 UAEWArenaTools::CreateRingSet()
{
	UWorld* World = RsEditorWorld();
	if (RsUsesGameArenaRings(World))
	{
		RsClearRingSet(World);
		TArray<AActor*> Looks;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->GetClass()->GetName() == RsLookClassName)
			{
				Looks.Add(*It);
			}
		}
		for (AActor* Look : Looks)
		{
			World->EditorDestroyActor(Look, true);
		}
		UE_LOG(LogAEWRingType, Log, TEXT("ring set: the template's own rings are replaced by new ones for %s"), *RsArenaName(World));
	}
	TArray<FString> Lines;
	FString Collected;
	RsReportSink = &Collected;
	const int32 Made = RsCreateRingSet(World, Lines);
	RsReportSink = nullptr;
	for (const FString& Line : Lines)
	{
		UE_LOG(LogAEWRingType, Log, TEXT("ring set: %s"), *Line);
	}
	UE_LOG(LogAEWRingType, Log, TEXT("ring set details: %s"), *Collected.Replace(TEXT("\n"), TEXT(" ")));
	if (Made > 0 && World)
	{
		TArray<UPackage*> Dirty;
		for (ULevel* Level : World->GetLevels())
		{
			if (Level && Level->GetOutermost()->IsDirty())
			{
				Dirty.Add(Level->GetOutermost());
			}
		}
		UEditorLoadingAndSavingUtils::SavePackages(Dirty, false);
		RsQueueApplyLook();
	}
	return Made;
}

int32 UAEWArenaTools::RingTypes()
{
	OpenRingLook();
	return RingShapes().Num();
}

bool UAEWArenaTools::ArenaHasRing()
{
	UWorld* World = RsEditorWorld();
	return World && RsAllRingActors(World).Num() > 0;
}

namespace
{
	struct FRsDefaultPart
	{
		const TCHAR* Prefix;
		const TCHAR* Everywhere;
		const TCHAR* Single;
	};

	const FRsDefaultPart RsDefaultParts[] = {
		{ TEXT("BP_Apron"), TEXT("ApronClass"), TEXT("ApronSide{0}Class") },
		{ TEXT("BP_Ring_Mat"), TEXT("RingMatClass"), nullptr },
		{ TEXT("Turnbuckle_Cover_1"), TEXT("TurnbuckleRow1Class"), TEXT("Corner{0}Row1Class") },
		{ TEXT("Turnbuckle_Cover_2"), TEXT("TurnbuckleRow2Class"), TEXT("Corner{0}Row2Class") },
		{ TEXT("Turnbuckle_Cover_3"), TEXT("TurnbuckleRow3Class"), TEXT("Corner{0}Row3Class") },
		{ TEXT("Cornerpost"), TEXT("CornerPostClass"), TEXT("Corner{0}PostClass") },
		{ TEXT("Corner_Joint"), TEXT("CornerJointClass"), nullptr },
	};

	bool RsLookChangesPart(AActor* Look, const FRsDefaultPart& Part)
	{
		bool bChanges = Look && RsGetObjectVariable<UClass>(Look, Part.Everywhere);
		for (int32 Number = 1; Look && Part.Single && Number <= 8; ++Number)
		{
			bChanges |= RsGetObjectVariable<UClass>(Look, FString(Part.Single).Replace(TEXT("{0}"), *FString::FromInt(Number))) != nullptr;
		}
		return bChanges;
	}

	void RsTakeOffRingChanges(UWorld* World)
	{
		AActor* Square = nullptr;
		const TArray<AActor*> SetRings = RsRingSet(World);
		for (AActor* SetRing : SetRings)
		{
			Square = RsRingVariant(SetRing) == 4 ? SetRing : Square;
		}
		AActor* SquareLook = Square ? RsFindLookFor(World, 4) : nullptr;
		UClass* PlainClass = Square ? RsPlainRingClass(Square) : nullptr;
		TMap<FName, UClass*> Classes;
		for (const FRsDefaultPart& Part : RsDefaultParts)
		{
			if (!RsLookChangesPart(SquareLook, Part))
			{
				continue;
			}
			UClass* ArenaClass = nullptr;
			for (AActor* SetRing : SetRings)
			{
				if (SetRing != Square && !ArenaClass && !RsLookChangesPart(RsFindLookFor(World, RsRingVariant(SetRing)), Part))
				{
					ArenaClass = RsArenaPart(SetRing, Part.Prefix).Arena;
				}
			}
			TInlineComponentArray<UChildActorComponent*> SquareParts(Square);
			for (const UChildActorComponent* SquarePart : SquareParts)
			{
				const FString PartName = SquarePart->GetName();
				if (!PartName.StartsWith(Part.Prefix) || PartName.StartsWith(TEXT("Corner_JointSet")) || PartName.StartsWith(TEXT("CornerpostSet")))
				{
					continue;
				}
				const USCS_Node* Node = RsFindInheritedNode(PlainClass, SquarePart->GetFName());
				const UChildActorComponent* Template = Node ? Cast<UChildActorComponent>(Node->ComponentTemplate) : nullptr;
				UClass* DefaultClass = ArenaClass ? ArenaClass : Template ? Template->GetChildActorClass().Get() : nullptr;
				if (DefaultClass)
				{
					Classes.Add(SquarePart->GetFName(), DefaultClass);
				}
			}
		}
		if (Square)
		{
			RsGivePartClasses(Square, Classes);
		}
		TArray<AActor*> Looks;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (It->GetClass()->GetName() == RsLookClassName)
			{
				Looks.Add(*It);
			}
		}
		for (AActor* Look : Looks)
		{
			World->EditorDestroyActor(Look, true);
		}
	}
}

int32 UAEWArenaTools::MakeArenaRings(bool bRebuild, bool bDefaultLook)
{
	UWorld* World = RsEditorWorld();
	if (!World || !ArenaHasRing())
	{
		RsReport(TEXT("Open an arena with a ring (BP_Ring) first."));
		return 0;
	}
	FScopedSlowTask Task(0.f, LOCTEXT("MakingRings", "Making the arena's rings..."));
	Task.MakeDialog();
	const int32 ShapeBefore = CurrentRingShape();
	const bool bNoRing = IsArenaNoRing();
	if (bRebuild)
	{
		if (bDefaultLook)
		{
			RsTakeOffRingChanges(World);
		}
		RsClearRingSet(World);
	}
	const int32 Made = CreateRingSet();
	if (Made == 0)
	{
		RsReport(TEXT("No ring was made. The Output Log says why."));
		return 0;
	}
	if (bNoRing)
	{
		RsSetArenaNoRing(World, true);
	}
	if (bRebuild && bDefaultLook)
	{
		for (int32 Sides : RingShapes())
		{
			RsSetEditingVariant(World, Sides);
			RsApplyLook(false);
		}
	}
	SetRingShape(ShapeBefore);
	World->MarkPackageDirty();
	return Made;
}

bool UAEWArenaTools::IsArenaNoRing()
{
	UWorld* World = RsEditorWorld();
	if (!World)
	{
		return false;
	}
	for (AActor* Ring : RsAllRingActors(World))
	{
		if (Ring->Tags.Contains(RsArenaNoRingTag))
		{
			return true;
		}
	}
	return false;
}

void UAEWArenaTools::SetArenaNoRing(bool bNoRing)
{
	UWorld* World = RsEditorWorld();
	if (World && bNoRing != IsArenaNoRing())
	{
		RsSetArenaNoRing(World, bNoRing);
		World->MarkPackageDirty();
	}
}

bool UAEWArenaTools::IsOctagonPreviewed()
{
	UWorld* World = RsEditorWorld();
	AActor* Ring = World ? RsEditingRing(World) : nullptr;
	return Ring && Ring->Tags.Contains(RsOctagonPreviewTag);
}

void UAEWArenaTools::SetOctagonPreview(bool bPreview)
{
	UWorld* World = RsEditorWorld();
	AActor* Ring = World ? RsEditingRing(World) : nullptr;
	if (!Ring || bPreview == Ring->Tags.Contains(RsOctagonPreviewTag))
	{
		return;
	}
	if (Ring->Tags.Contains(RsCageTag))
	{
		RsRefreshCage(World, Ring, nullptr);
	}
	if (!Ring)
	{
		return;
	}
	if (bPreview)
	{
		Ring->Tags.AddUnique(RsOctagonPreviewTag);
	}
	else
	{
		Ring->Tags.Remove(RsOctagonPreviewTag);
	}
	Ring->MarkPackageDirty();
	RsPreviewRingAsInGame(Ring);
}

AActor* UAEWArenaTools::CurrentRingLook()
{
	UWorld* World = RsEditorWorld();
	return World ? RsFindLook(World) : nullptr;
}

TArray<int32> UAEWArenaTools::RingShapes()
{
	TArray<int32> Shapes;
	if (UWorld* World = RsEditorWorld())
	{
		for (AActor* Ring : RsRingSet(World))
		{
			Shapes.AddUnique(RsRingVariant(Ring));
		}
	}
	return Shapes;
}

int32 UAEWArenaTools::CurrentRingShape()
{
	UWorld* World = RsEditorWorld();
	AActor* Editing = World ? RsEditingRing(World) : nullptr;
	return Editing ? RsRingVariant(Editing) : 4;
}

void UAEWArenaTools::SetRingShape(int32 Sides)
{
	UWorld* World = RsEditorWorld();
	if (!World || !RingShapes().Contains(Sides) || CurrentRingShape() == Sides)
	{
		return;
	}
	RsSetEditingVariant(World, Sides);
	World->MarkPackageDirty();
	RsQueueApplyLook();
}

namespace
{
	const TCHAR* RsItemTables[] = {
		TEXT("/Game/GameData/Assets/DataTable/Arena/DT_ArenaRingApron.DT_ArenaRingApron"),
		TEXT("/Game/GameData/Assets/DataTable/Arena/DT_ArenaRingMat.DT_ArenaRingMat"),
		TEXT("/Game/GameData/Assets/DataTable/Arena/DT_ArenaRingTurnbuckleCover.DT_ArenaRingTurnbuckleCover"),
	};

	const FProperty* RsRowProperty(const UScriptStruct* Row, const TCHAR* Name)
	{
		const FString Start = FString(Name) + TEXT("_");
		for (TFieldIterator<FProperty> It(Row); It; ++It)
		{
			if (It->GetName() == Name || It->GetName().StartsWith(Start))
			{
				return *It;
			}
		}
		return nullptr;
	}

	FString RsRowPath(const UScriptStruct* Row, const uint8* Data, const TCHAR* Name)
	{
		const FSoftObjectProperty* Property = CastField<FSoftObjectProperty>(RsRowProperty(Row, Name));
		const FString Path = Property ? Property->GetPropertyValue_InContainer(Data).ToSoftObjectPath().ToString() : FString();
		return Path == TEXT("None") ? FString() : Path;
	}

	FString RsItemName(const FString& MaterialPath)
	{
		const FString Folder = FPackageName::GetLongPackagePath(FPackageName::ObjectPathToPackageName(MaterialPath));
		TArray<FString> Words;
		FPackageName::GetShortName(FPackageName::GetLongPackagePath(Folder)).ParseIntoArray(Words, TEXT("_"));
		if (Words.Num() > 1 && Words[0].IsNumeric())
		{
			Words.RemoveAt(0);
		}
		return FName::NameToDisplayString(FString::Join(Words, TEXT("_")), false);
	}

	bool RsIsTallPad(const UClass* Class)
	{
		return Class && Class->GetName().StartsWith(TEXT("BP_TB_Cover_Type02"));
	}

	AActor* RsWidenLookVariable(UWorld* World, AActor* Look, const FString& Variable)
	{
		UBlueprint* Blueprint = Cast<UBlueprint>(Look->GetClass()->ClassGeneratedBy);
		const int32 Index = Blueprint ? FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, FName(*Variable)) : INDEX_NONE;
		if (Index == INDEX_NONE)
		{
			return nullptr;
		}
		Blueprint->Modify();
		Blueprint->NewVariables[Index].VarType.PinSubCategoryObject = AActor::StaticClass();
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		UEditorLoadingAndSavingUtils::SavePackages({ Blueprint->GetOutermost() }, false);
		return RsFindLook(World);
	}

	AActor* RsSetLookClass(UWorld* World, AActor* Look, const FString& Variable, UClass* Model)
	{
		FClassProperty* Property = FindFProperty<FClassProperty>(Look->GetClass(), FName(*Variable));
		if (Property && !Model->IsChildOf(Property->MetaClass))
		{
			Look = RsWidenLookVariable(World, Look, Variable);
			Property = Look ? FindFProperty<FClassProperty>(Look->GetClass(), FName(*Variable)) : nullptr;
		}
		if (!Property)
		{
			return nullptr;
		}
		Look->Modify();
		Property->SetObjectPropertyValue_InContainer(Look, Model);
		return Look;
	}

	FString RsPadRow(int32 Row, int32 Corner)
	{
		return Corner > 0 ? FString::Printf(TEXT("Corner%dRow%d"), Corner, Row) : FString::Printf(TEXT("TurnbuckleRow%d"), Row);
	}

	FString RsItemPrefix(EAEWRingItemKind Kind, int32 Row, int32 Spot)
	{
		switch (Kind)
		{
		case EAEWRingItemKind::Apron:
			return Spot > 0 ? FString::Printf(TEXT("ApronSide%d"), Spot) : FString(TEXT("Apron"));
		case EAEWRingItemKind::Mat:
			return TEXT("Mat");
		default:
			return RsPadRow(FMath::Max(Row, 1), Spot);
		}
	}

	const TCHAR* RsItemPart(EAEWRingItemKind Kind)
	{
		return Kind == EAEWRingItemKind::Apron ? TEXT("BP_Apron") : TEXT("Turnbuckle_Cover_");
	}

	TArray<UChildActorComponent*> RsPartsAtSpot(AActor* Ring, EAEWRingItemKind Kind, int32 Spot, bool bElsewhere)
	{
		const float Tolerance = Kind == EAEWRingItemKind::Apron ? 2.f : 8.f;
		TArray<UChildActorComponent*> Out;
		TArray<float> Angles;
		TInlineComponentArray<UChildActorComponent*> Children(Ring);
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (UChildActorComponent* Child : Children)
			{
				float Distance = 0.f;
				const float Angle = RsRingLocalAngle(Ring, Child, Distance);
				if (Distance < 100.f || !Child->GetName().StartsWith(RsItemPart(Kind)))
				{
					continue;
				}
				if (Pass == 0)
				{
					RsAddUniqueAngle(Angles, Angle, Tolerance);
				}
				else if ((RsSortedSlot(Angles, Angle, Tolerance) == Spot) != bElsewhere)
				{
					Out.Add(Child);
				}
			}
		}
		return Out;
	}

	AActor* RsLookWithSpots(UWorld* World)
	{
		AActor* Look = RsFindLook(World);
		if (Look && !Look->GetClass()->FindPropertyByName(TEXT("Corner1Row1EditMaterial")))
		{
			RsEnsureLookClass(FPackageName::GetLongPackagePath(Look->GetClass()->GetOutermost()->GetName()).LeftChop(9));
			Look = RsFindLook(World);
		}
		return Look;
	}

	UClass* RsPadClassNow(AActor* Look, int32 Row, int32 Spot)
	{
		UClass* Class = Spot > 0 ? RsGetObjectVariable<UClass>(Look, RsPadRow(Row, Spot) + TEXT("Class")) : nullptr;
		return Class ? Class : RsGetObjectVariable<UClass>(Look, RsPadRow(Row, 0) + TEXT("Class"));
	}
}

TArray<FAEWRingItem> UAEWArenaTools::RingItems(EAEWRingItemKind Kind)
{
	TArray<FAEWRingItem> Items;
	UDataTable* Table = LoadObject<UDataTable>(nullptr, RsItemTables[static_cast<int32>(Kind)], nullptr, LOAD_NoWarn | LOAD_Quiet);
	UDataTable* Shop = LoadObject<UDataTable>(
		nullptr, TEXT("/Game/GameData/Assets/DataTable/Unlockable/DT_UnlockableItemParam.DT_UnlockableItemParam"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	const UScriptStruct* Row = Table ? Table->GetRowStruct() : nullptr;
	if (!Row)
	{
		return Items;
	}
	const FIntProperty* ItemId = CastField<FIntProperty>(RsRowProperty(Row, TEXT("ItemId")));
	const UScriptStruct* ShopRow = Shop ? Shop->GetRowStruct() : nullptr;
	const FTextProperty* ShopText = ShopRow ? CastField<FTextProperty>(RsRowProperty(ShopRow, TEXT("DisplayText"))) : nullptr;
	for (const TPair<FName, uint8*>& Entry : Table->GetRowMap())
	{
		FAEWRingItem Item;
		Item.Material = RsRowPath(Row, Entry.Value, TEXT("Material"));
		Item.Model = RsRowPath(Row, Entry.Value, TEXT("Object"));
		if (Item.Material.IsEmpty())
		{
			continue;
		}
		Item.Name = RsItemName(Item.Material);
		const FName ShopName(*FString::Printf(TEXT("Item%d"), ItemId ? ItemId->GetPropertyValue_InContainer(Entry.Value) : 0));
		if (const uint8* ShopData = ShopRow ? Shop->FindRowUnchecked(ShopName) : nullptr)
		{
			Item.Picture = RsRowPath(ShopRow, ShopData, TEXT("ThumbnailsAssetPath"));
			const FText Text = ShopText ? ShopText->GetPropertyValue_InContainer(ShopData) : FText();
			if (!Text.IsEmpty() && !Text.ToString().Contains(TEXT("MISSING STRING")))
			{
				Item.Name = Text.ToString();
			}
		}
		Item.bInProject = FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Item.Material))
			&& (Item.Model.IsEmpty() || FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Item.Model)));
		Items.Add(Item);
	}
	return Items;
}

UTexture* UAEWArenaTools::RingItemPicture(const FAEWRingItem& Item)
{
	if (Item.Picture.IsEmpty() || !FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Item.Picture)))
	{
		return nullptr;
	}
	UTexture* Texture = LoadObject<UTexture>(nullptr, *Item.Picture, nullptr, LOAD_NoWarn | LOAD_Quiet);
	return Texture ? RsSharpTexture(Texture) : nullptr;
}

FString UAEWArenaTools::CurrentRingItem(EAEWRingItemKind Kind, int32 PadRow, int32 Spot)
{
	UWorld* World = RsEditorWorld();
	AActor* Look = World ? RsFindLook(World) : nullptr;
	if (!Look)
	{
		return FString();
	}
	const UObject* Material = RsLookObject(Look, RsItemPrefix(Kind, PadRow, Spot) + TEXT("EditMaterial"));
	Material = Material ? Material : RsLookObject(Look, RsItemPrefix(Kind, PadRow, 0) + TEXT("EditMaterial"));
	return Material ? FPackageName::ObjectPathToPackageName(Material->GetPathName()) : FString();
}

bool UAEWArenaTools::RingSpotHasOwnItem(EAEWRingItemKind Kind, int32 Spot)
{
	UWorld* World = RsEditorWorld();
	AActor* Look = World && Spot > 0 ? RsFindLook(World) : nullptr;
	bool bOwn = false;
	for (int32 Row = 1; Look && Row <= 3; ++Row)
	{
		const FString Prefix = RsItemPrefix(Kind, Row, Spot);
		bOwn |= RsLookObject(Look, Prefix + TEXT("EditMaterial")) || RsLookObject(Look, Prefix + TEXT("Class"));
	}
	return bOwn;
}

void UAEWArenaTools::ClearRingSpot(EAEWRingItemKind Kind, int32 Spot)
{
	UWorld* World = RsEditorWorld();
	AActor* Look = World ? RsFindLook(World) : nullptr;
	AActor* Ring = World ? RsEditingRing(World) : nullptr;
	if (!Look || !Ring || !RingSpotHasOwnItem(Kind, Spot))
	{
		return;
	}
	const TArray<UChildActorComponent*> Others = RsPartsAtSpot(Ring, Kind, Spot, true);
	const int32 Rows = Kind == EAEWRingItemKind::Apron ? 1 : 3;
	for (int32 Row = 1; Row <= Rows; ++Row)
	{
		Look->Modify();
		RsSetObjectVariable(Look, RsItemPrefix(Kind, Row, Spot) + TEXT("EditMaterial"), nullptr);
		RsSetObjectVariable(Look, RsItemPrefix(Kind, Row, Spot) + TEXT("Class"), nullptr);
		const FString Common = Kind == EAEWRingItemKind::Apron ? FString(TEXT("ApronClass")) : RsPadRow(Row, 0) + TEXT("Class");
		const FString Part = Kind == EAEWRingItemKind::Apron ? FString(RsItemPart(Kind)) : FString::Printf(TEXT("Turnbuckle_Cover_%d"), Row);
		UChildActorComponent* const* Other = Others.FindByPredicate([&Part](const UChildActorComponent* Child)
		{
			return Child->GetName().StartsWith(Part);
		});
		if (Other && (*Other)->GetChildActorClass() && !RsLookObject(Look, Common))
		{
			Look = RsSetLookClass(World, Look, Common, (*Other)->GetChildActorClass());
			if (!Look)
			{
				return;
			}
		}
	}
	RsUnwrapActorTree(Ring, 0);
	for (UChildActorComponent* Child : RsPartsAtSpot(Ring, Kind, Spot, false))
	{
		TArray<UMeshComponent*> Meshes;
		RsGatherMeshes(Child->GetChildActor(), Meshes, 0);
		for (UMeshComponent* Mesh : Meshes)
		{
			RsResetToDefaultMaterials(Mesh);
		}
	}
	Ring->RerunConstructionScripts();
	Look->MarkPackageDirty();
	RsQueueApplyLook();
}

namespace
{
	bool RsMeshBox(const UMeshComponent* Mesh, FBox& Out)
	{
		if (const USkinnedMeshComponent* Skinned = Cast<USkinnedMeshComponent>(Mesh))
		{
			if (Skinned->SkeletalMesh)
			{
				Out = Skinned->SkeletalMesh->GetImportedBounds().GetBox();
				return true;
			}
		}
		if (const UStaticMeshComponent* Static = Cast<UStaticMeshComponent>(Mesh))
		{
			if (Static->GetStaticMesh())
			{
				Out = Static->GetStaticMesh()->GetBoundingBox();
				return true;
			}
		}
		return false;
	}
}

void UAEWArenaTools::MarkRingSpot(EAEWRingItemKind Kind, int32 PadRow, int32 Spot)
{
	UWorld* World = RsEditorWorld();
	ULineBatchComponent* Lines = World ? World->PersistentLineBatcher : nullptr;
	if (!Lines)
	{
		return;
	}
	Lines->Flush();
	AActor* Ring = Spot > 0 ? RsEditingRing(World) : nullptr;
	if (!Ring || Ring->IsTemporarilyHiddenInEditor())
	{
		return;
	}
	const FLinearColor LineColor(0.f, 1.f, 1.f);
	FBox Whole(ForceInit);
	for (UChildActorComponent* Child : RsPartsAtSpot(Ring, Kind, Spot, false))
	{
		if (Kind == EAEWRingItemKind::TurnbuckleCover && PadRow > 0
			&& !Child->GetName().StartsWith(FString::Printf(TEXT("Turnbuckle_Cover_%d"), PadRow)))
		{
			continue;
		}
		TArray<UMeshComponent*> Meshes;
		RsGatherMeshes(Child->GetChildActor(), Meshes, 0);
		for (UMeshComponent* Mesh : Meshes)
		{
			FBox Box(ForceInit);
			if (!Mesh->IsVisible() || !RsMeshBox(Mesh, Box))
			{
				continue;
			}
			Box = Box.ExpandBy(3.f);
			const FTransform Place = Mesh->GetComponentTransform();
			Whole += Box.TransformBy(Place);
			Lines->DrawSolidBox(Box, Place, FColor(0, 255, 255, 70), SDPG_Foreground, 0.f);
			FVector Corners[8];
			for (int32 Index = 0; Index < 8; ++Index)
			{
				Corners[Index] = Place.TransformPosition(FVector(
					Index & 1 ? Box.Max.X : Box.Min.X, Index & 2 ? Box.Max.Y : Box.Min.Y, Index & 4 ? Box.Max.Z : Box.Min.Z));
			}
			for (int32 Index = 0; Index < 8; ++Index)
			{
				for (int32 Bit = 1; Bit < 8; Bit <<= 1)
				{
					if (!(Index & Bit))
					{
						Lines->DrawLine(Corners[Index], Corners[Index | Bit], LineColor, SDPG_Foreground, 3.f, 0.f);
					}
				}
			}
		}
	}
	if (Whole.IsValid)
	{
		const FVector Tip(Whole.GetCenter().X, Whole.GetCenter().Y, Whole.Max.Z + 40.f);
		Lines->DrawLine(Tip + FVector(0.f, 0.f, 160.f), Tip, LineColor, SDPG_Foreground, 10.f, 0.f);
		for (const FVector& Side : { FVector(35.f, 0.f, 45.f), FVector(-35.f, 0.f, 45.f), FVector(0.f, 35.f, 45.f), FVector(0.f, -35.f, 45.f) })
		{
			Lines->DrawLine(Tip + Side, Tip, LineColor, SDPG_Foreground, 10.f, 0.f);
		}
	}
	GEditor->RedrawLevelEditingViewports();
}

bool UAEWArenaTools::SetRingItem(EAEWRingItemKind Kind, int32 PadRow, int32 Spot, const FAEWRingItem& Item)
{
	UWorld* World = RsEditorWorld();
	AActor* Look = World ? RsLookWithSpots(World) : nullptr;
	UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, *Item.Material, nullptr, LOAD_NoWarn | LOAD_Quiet);
	UE_LOG(LogAEWRingType, Log, TEXT("item picked: %s for %s (%s, look %s)"), *Item.Material, *RsItemPrefix(Kind, PadRow, Spot),
		Material ? TEXT("loaded") : TEXT("NOT LOADED"), Look ? *Look->GetActorLabel() : TEXT("MISSING"));
	if (!Look || !Material)
	{
		return false;
	}
	if (Kind != EAEWRingItemKind::TurnbuckleCover)
	{
		Look->Modify();
		RsSetObjectVariable(Look, RsItemPrefix(Kind, 1, Spot) + TEXT("EditMaterial"), Material);
	}
	else
	{
		UClass* Model = LoadObject<UClass>(nullptr, *Item.Model, nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (!Model)
		{
			return false;
		}
		const bool bTall = RsIsTallPad(Model);
		const bool bTallNow = RsIsTallPad(RsPadClassNow(Look, 1, Spot));
		const int32 First = bTall || bTallNow || PadRow == 0 ? 1 : PadRow;
		const int32 Last = bTall ? 1 : bTallNow || PadRow == 0 ? 3 : PadRow;
		for (int32 Row = First; Row <= Last; ++Row)
		{
			Look = RsSetLookClass(World, Look, RsPadRow(Row, Spot) + TEXT("Class"), Model);
			if (!Look)
			{
				return false;
			}
			RsSetObjectVariable(Look, RsPadRow(Row, Spot) + TEXT("EditMaterial"), Material);
		}
	}
	Look->MarkPackageDirty();
	RsQueueApplyLook();
	return true;
}

namespace
{
	void RsRemovePresets(const FString& Level)
	{
		const TArray<UObject*> Presets = UAEWArenaTools::RingPresetsOf(Level);
		if (Presets.Num() == 0)
		{
			return;
		}
		RsTakeOffLabels(Presets, FString());
		ObjectTools::ForceDeleteObjects(Presets, false);
	}
}

TArray<FString> UAEWArenaTools::GameArenas()
{
	TArray<FString> Arenas;
	FString Folder;
	if (FPackageName::TryConvertLongPackageNameToFilename(GetDefault<UAEWArenaMakerSettings>()->TemplateRoot.Path, Folder))
	{
		IFileManager::Get().FindFiles(Arenas, *(Folder / TEXT("*")), false, true);
		Arenas.Sort();
	}
	return Arenas;
}

TArray<FString> UAEWArenaTools::OtherGameArenas()
{
	TArray<FString> Arenas = GameArenas();
	UWorld* World = RsEditorWorld();
	if (AActor* Look = World ? RsFindLook(World) : nullptr)
	{
		Arenas.Remove(RsLevelOfLook(World, Look));
	}
	return Arenas;
}

bool UAEWArenaTools::ArenaUsesTheseRings(const FString& Arena)
{
	UWorld* World = RsEditorWorld();
	AActor* Look = World ? RsFindLook(World) : nullptr;
	return Look && RsIsPresetOf(Arena, Look->GetClass());
}

void UAEWArenaTools::UseRingsInArenas(const TArray<FString>& Arenas, bool bUse)
{
	UWorld* World = RsEditorWorld();
	AActor* Look = World ? RsFindLook(World) : nullptr;
	if (!Look)
	{
		return;
	}
	const FString OwnLevel = RsLevelOfLook(World, Look);
	FScopedSlowTask Task(Arenas.Num(), LOCTEXT("UseRingsElsewhere", "Updating the game's arenas..."));
	Task.MakeDialogDelayed(0.5f);
	for (const FString& Arena : Arenas)
	{
		Task.EnterProgressFrame();
		if (Arena == OwnLevel)
		{
			continue;
		}
		const bool bOurs = RsIsPresetOf(Arena, Look->GetClass());
		if (bUse ? !bOurs : bOurs)
		{
			RsRemovePresets(Arena);
		}
		if (!bUse)
		{
			continue;
		}
		int32 Written = 0;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			const int32 Sides = It->GetClass() == Look->GetClass() ? RsLookSides(*It) : 0;
			const FString OwnPreset = RingPresetFolder() / FString::Printf(TEXT("RSP_%s_%d"), *OwnLevel, Sides);
			bool bChanged = false;
			if (Sides > 0 && FPackageName::DoesPackageExist(OwnPreset) && RsWritePreset(*It, Arena, Sides, bChanged))
			{
				++Written;
			}
		}
		UE_LOG(LogAEWRingType, Log, TEXT("%s now gets these rings in game (%d shapes); %s"), *Arena, Written, *RsLinkPresetsToArena(World, Arena));
	}
}

void UAEWArenaTools::OpenRingBlueprint()
{
	UWorld* World = RsEditorWorld();
	AActor* Ring = World ? RsEditingRing(World) : nullptr;
	UBlueprint* Blueprint = Ring ? Cast<UBlueprint>(Ring->GetClass()->ClassGeneratedBy) : nullptr;
	if (Blueprint && GEditor)
	{
		GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Blueprint);
	}
}

void UAEWArenaTools::OpenRingLook()
{
	FGlobalTabmanager::Get()->TryInvokeTab(FName(TEXT("AEWRingLook")));
}

#undef LOCTEXT_NAMESPACE
