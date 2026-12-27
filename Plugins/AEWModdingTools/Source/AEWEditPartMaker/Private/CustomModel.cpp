#include "CustomModel.h"
#include "AEWPackaging.h"

#include "AnimGraphNode_CopyPoseFromMesh.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_LocalRefPose.h"
#include "AnimGraphNode_Root.h"
#include "AnimationGraphSchema.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "Animation/Skeleton.h"
#include "AssetRegistryModule.h"
#include "Components/SkeletalMeshComponent.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/SkeletalMesh.h"
#include "Factories/AnimBlueprintFactory.h"
#include "FileHelpers.h"
#include "GameFramework/Character.h"
#include "HAL/FileManager.h"
#include "K2Node_CallFunction.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_Event.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ReferenceSkeleton.h"
#include "UObject/Package.h"

namespace CustomModel
{
	namespace
	{
		const TCHAR* GameSkeleton = TEXT("/Game/GameData/Resources/Models/WrestlerData/Elite_Roster_Base_Male/SKEL_Elite_Roster_Base_Male.SKEL_Elite_Roster_Base_Male");
		const TCHAR* SkeletonPackage = TEXT("/Game/GameData/Resources/Models/Create/Chara/CustomModel/SKEL_CustomModel");
		const TCHAR* BlueprintPackage = TEXT("/Game/GameData/Resources/Models/Create/Chara/CustomModel/PABP_CustomModel");
		const TCHAR* LabelPackage = TEXT("/Game/GameData/Resources/Models/Create/Chara/CustomModel/PAL_CustomModel");

		FString ObjectPath(const FString& PackageName)
		{
			return PackageName + TEXT(".") + FPackageName::GetShortName(PackageName);
		}

		template <typename T>
		T* LoadShared(const TCHAR* PackageName)
		{
			return FPackageName::DoesPackageExist(PackageName) ? LoadObject<T>(nullptr, *ObjectPath(PackageName)) : nullptr;
		}

		void Discard(UObject* Object)
		{
			if (Object)
			{
				Object->ClearFlags(RF_Public | RF_Standalone);
				Object->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
			}
		}

		USkeleton* MakeSkeleton()
		{
			const USkeleton* Source = LoadObject<USkeleton>(nullptr, GameSkeleton);
			if (!Source)
			{
				return nullptr;
			}
			const FReferenceSkeleton& Bones = Source->GetReferenceSkeleton();
			const TArray<FMeshBoneInfo>& Infos = Bones.GetRawRefBoneInfo();
			const TArray<FTransform>& Poses = Bones.GetRawRefBonePose();
			if (Bones.FindRawBoneIndex(TEXT("J_Head")) == INDEX_NONE)
			{
				return nullptr;
			}

			USkeletalMesh* Mesh = NewObject<USkeletalMesh>(GetTransientPackage());
			{
				FReferenceSkeletonModifier Modifier(Mesh->GetRefSkeleton(), nullptr);
				for (int32 Index = 0; Index < Infos.Num(); ++Index)
				{
					Modifier.Add(FMeshBoneInfo(Infos[Index].Name, Infos[Index].Name.ToString(), Infos[Index].ParentIndex), Poses[Index]);
				}
			}

			USkeleton* Skeleton = NewObject<USkeleton>(CreatePackage(SkeletonPackage), FName(*FPackageName::GetShortName(SkeletonPackage)), RF_Public | RF_Standalone);
			if (!Skeleton->MergeAllBonesToBoneTree(Mesh))
			{
				Discard(Skeleton);
				return nullptr;
			}
			FAssetRegistryModule::AssetCreated(Skeleton);
			Skeleton->MarkPackageDirty();
			return Skeleton;
		}

		UEdGraphPin* PosePin(UEdGraphNode* Node, EEdGraphPinDirection Direction)
		{
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin->Direction == Direction && UAnimationGraphSchema::IsLocalSpacePosePin(Pin->PinType))
				{
					return Pin;
				}
			}
			return nullptr;
		}

		bool Connect(UEdGraphPin* From, UEdGraphPin* To)
		{
			return From && To && From->GetOwningNode()->GetGraph()->GetSchema()->TryCreateConnection(From, To);
		}

		bool FindBody(UEdGraph* Graph, FName Variable)
		{
			const TArray<UEdGraphNode*> Old = Graph->Nodes;
			for (UEdGraphNode* Node : Old)
			{
				Graph->RemoveNode(Node);
			}

			FGraphNodeCreator<UK2Node_Event> EventCreator(*Graph);
			UK2Node_Event* Event = EventCreator.CreateNode(false);
			Event->EventReference.SetExternalMember(TEXT("BlueprintUpdateAnimation"), UAnimInstance::StaticClass());
			Event->bOverrideFunction = true;
			EventCreator.Finalize();

			FGraphNodeCreator<UK2Node_CallFunction> PawnCreator(*Graph);
			UK2Node_CallFunction* Pawn = PawnCreator.CreateNode(false);
			Pawn->FunctionReference.SetExternalMember(TEXT("TryGetPawnOwner"), UAnimInstance::StaticClass());
			Pawn->NodePosY = 200;
			PawnCreator.Finalize();

			FGraphNodeCreator<UK2Node_DynamicCast> CastCreator(*Graph);
			UK2Node_DynamicCast* AsCharacter = CastCreator.CreateNode(false);
			AsCharacter->TargetType = ACharacter::StaticClass();
			AsCharacter->SetPurity(false);
			AsCharacter->NodePosX = 300;
			CastCreator.Finalize();

			FGraphNodeCreator<UK2Node_VariableGet> MeshCreator(*Graph);
			UK2Node_VariableGet* Mesh = MeshCreator.CreateNode(false);
			Mesh->VariableReference.SetExternalMember(TEXT("Mesh"), ACharacter::StaticClass());
			Mesh->NodePosX = 620;
			Mesh->NodePosY = 200;
			MeshCreator.Finalize();

			FGraphNodeCreator<UK2Node_VariableSet> SetCreator(*Graph);
			UK2Node_VariableSet* Set = SetCreator.CreateNode(false);
			Set->VariableReference.SetSelfMember(Variable);
			Set->NodePosX = 860;
			SetCreator.Finalize();

			return Connect(Event->FindPin(UEdGraphSchema_K2::PN_Then), AsCharacter->GetExecPin())
				&& Connect(Pawn->GetReturnValuePin(), AsCharacter->GetCastSourcePin())
				&& Connect(AsCharacter->GetValidCastPin(), Set->GetExecPin())
				&& Connect(AsCharacter->GetCastResultPin(), Mesh->FindPin(UEdGraphSchema_K2::PN_Self))
				&& Connect(Mesh->FindPin(TEXT("Mesh"), EGPD_Output), Set->FindPin(Variable, EGPD_Input));
		}

		TArray<FBranchFilter> KeepFaceInPlace(const USkeleton* Skeleton)
		{
			const FReferenceSkeleton& Bones = Skeleton->GetReferenceSkeleton();
			const TArray<FMeshBoneInfo>& Infos = Bones.GetRawRefBoneInfo();
			const int32 Head = Bones.FindRawBoneIndex(TEXT("J_Head"));
			TArray<bool> OnHead;
			OnHead.Init(false, Infos.Num());
			TArray<FBranchFilter> Filters;
			const auto IsHolder = [&Infos](int32 Index) { return Infos[Index].Name.ToString().StartsWith(TEXT("N_"), ESearchCase::CaseSensitive); };
			const auto Add = [&Infos, &Filters](int32 Index, int32 Depth)
			{
				FBranchFilter& Filter = Filters.AddDefaulted_GetRef();
				Filter.BoneName = Infos[Index].Name;
				Filter.BlendDepth = Depth;
			};
			for (int32 Index = 0; Index < Infos.Num(); ++Index)
			{
				const int32 Parent = Infos[Index].ParentIndex;
				OnHead[Index] = Parent != INDEX_NONE && (Parent == Head || OnHead[Parent]);
				if (!OnHead[Index] || !IsHolder(Index))
				{
					continue;
				}
				Add(Index, 0);
				for (int32 Child = Index + 1; Child < Infos.Num(); ++Child)
				{
					if (Infos[Child].ParentIndex == Index && !IsHolder(Child))
					{
						Add(Child, -1);
					}
				}
			}
			return Filters;
		}

		bool CopyBody(UAnimBlueprint* Blueprint, FName Variable)
		{
			TArray<UEdGraph*> Graphs;
			Blueprint->GetAllGraphs(Graphs);
			for (UEdGraph* Graph : Graphs)
			{
				TArray<UAnimGraphNode_Root*> Roots;
				Graph->GetNodesOfClass(Roots);
				if (Roots.Num() != 1)
				{
					continue;
				}

				FGraphNodeCreator<UK2Node_VariableGet> GetCreator(*Graph);
				UK2Node_VariableGet* Get = GetCreator.CreateNode(false);
				Get->VariableReference.SetSelfMember(Variable);
				Get->NodePosX = Roots[0]->NodePosX - 1000;
				Get->NodePosY = Roots[0]->NodePosY + 40;
				GetCreator.Finalize();

				FGraphNodeCreator<UAnimGraphNode_CopyPoseFromMesh> CopyCreator(*Graph);
				UAnimGraphNode_CopyPoseFromMesh* Copy = CopyCreator.CreateNode(false);
				Copy->Node.bUseAttachedParent = false;
				Copy->Node.bUseMeshPose = false;
				Copy->NodePosX = Roots[0]->NodePosX - 700;
				Copy->NodePosY = Roots[0]->NodePosY;
				CopyCreator.Finalize();

				FGraphNodeCreator<UAnimGraphNode_LocalRefPose> RestCreator(*Graph);
				UAnimGraphNode_LocalRefPose* Rest = RestCreator.CreateNode(false);
				Rest->NodePosX = Roots[0]->NodePosX - 700;
				Rest->NodePosY = Roots[0]->NodePosY + 160;
				RestCreator.Finalize();

				FGraphNodeCreator<UAnimGraphNode_LayeredBoneBlend> LayerCreator(*Graph);
				UAnimGraphNode_LayeredBoneBlend* Layer = LayerCreator.CreateNode(false);
				if (Layer->Node.LayerSetup.Num() == 1)
				{
					Layer->Node.LayerSetup[0].BranchFilters = KeepFaceInPlace(Blueprint->TargetSkeleton);
				}
				Layer->NodePosX = Roots[0]->NodePosX - 350;
				Layer->NodePosY = Roots[0]->NodePosY;
				LayerCreator.Finalize();

				return Layer->Node.LayerSetup.Num() == 1 && Layer->Node.LayerSetup[0].BranchFilters.Num() > 0
					&& Connect(PosePin(Rest, EGPD_Output), Layer->FindPin(TEXT("BlendPoses_0"), EGPD_Input))
					&& Connect(PosePin(Layer, EGPD_Output), PosePin(Roots[0], EGPD_Input))
					&& Connect(Get->FindPin(Variable, EGPD_Output), Copy->FindPin(TEXT("SourceMeshComponent"), EGPD_Input))
					&& Connect(PosePin(Copy, EGPD_Output), Layer->FindPin(TEXT("BasePose"), EGPD_Input));
			}
			return false;
		}

		UAnimBlueprint* MakeBlueprint(USkeleton* Skeleton)
		{
			UAnimBlueprintFactory* Factory = NewObject<UAnimBlueprintFactory>();
			Factory->ParentClass = UAnimInstance::StaticClass();
			Factory->TargetSkeleton = Skeleton;
			UAnimBlueprint* Blueprint = Cast<UAnimBlueprint>(Factory->FactoryCreateNew(UAnimBlueprint::StaticClass(), CreatePackage(BlueprintPackage),
				FName(*FPackageName::GetShortName(BlueprintPackage)), RF_Public | RF_Standalone, nullptr, GWarn));
			if (!Blueprint)
			{
				return nullptr;
			}

			const FName Variable(TEXT("MasterMesh"));
			FEdGraphPinType Type;
			Type.PinCategory = UEdGraphSchema_K2::PC_Object;
			Type.PinSubCategoryObject = USkeletalMeshComponent::StaticClass();
			const bool bMade = Blueprint->UbergraphPages.Num() > 0
				&& FBlueprintEditorUtils::AddMemberVariable(Blueprint, Variable, Type)
				&& FindBody(Blueprint->UbergraphPages[0], Variable)
				&& CopyBody(Blueprint, Variable);
			if (bMade)
			{
				FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
				FKismetEditorUtilities::CompileBlueprint(Blueprint);
			}
			if (!bMade || Blueprint->Status == BS_Error || !Blueprint->GeneratedClass)
			{
				Discard(Blueprint);
				return nullptr;
			}
			FAssetRegistryModule::AssetCreated(Blueprint);
			Blueprint->MarkPackageDirty();
			return Blueprint;
		}
	}

	void MakeShared(TArray<FString>& Log)
	{
		const bool bLabelled = FPackageName::DoesPackageExist(LabelPackage) && AEWPackaging::IsEssentialLabel(LabelPackage);
		if (bLabelled && FPackageName::DoesPackageExist(SkeletonPackage) && FPackageName::DoesPackageExist(BlueprintPackage))
		{
			return;
		}

		const FString Marker = FPaths::ProjectSavedDir() / TEXT("AEWCustomModelInProgress.txt");
		if (FPaths::FileExists(Marker))
		{
			Log.Add(FString::Printf(TEXT("warning: the editor closed while SKEL_CustomModel and PABP_CustomModel were being made; not trying again. Delete %s to retry."), *Marker));
			return;
		}
		FFileHelper::SaveStringToFile(TEXT("custom model"), *Marker);

		TArray<UPackage*> ToSave;
		USkeleton* Skeleton = LoadShared<USkeleton>(SkeletonPackage);
		if (!Skeleton)
		{
			Skeleton = MakeSkeleton();
			if (Skeleton)
			{
				ToSave.Add(Skeleton->GetOutermost());
				Log.Add(FString::Printf(TEXT("made %s, the skeleton for wrestlers with their own face bones."), SkeletonPackage));
			}
			else
			{
				Log.Add(TEXT("warning: couldn't make SKEL_CustomModel from SKEL_Elite_Roster_Base_Male."));
			}
		}
		UAnimBlueprint* Blueprint = Skeleton ? LoadShared<UAnimBlueprint>(BlueprintPackage) : nullptr;
		if (Skeleton && !Blueprint)
		{
			Blueprint = MakeBlueprint(Skeleton);
			if (Blueprint)
			{
				ToSave.Add(Blueprint->GetOutermost());
				Log.Add(FString::Printf(TEXT("made %s, the blueprint that moves them with the body."), BlueprintPackage));
			}
			else
			{
				Log.Add(TEXT("warning: couldn't make PABP_CustomModel."));
			}
		}
		if (Skeleton && Blueprint)
		{
			AEWPackaging::AddToEssentials(LabelPackage, { Skeleton, Blueprint }, ToSave, &Log);
		}
		if (ToSave.Num() > 0)
		{
			UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
		}
		IFileManager::Get().Delete(*Marker);
	}

	bool UsesSharedSkeleton(const USkeletalMesh* Mesh)
	{
		const USkeleton* Skeleton = Mesh ? Mesh->GetSkeleton() : nullptr;
		return Skeleton && Skeleton->GetOutermost()->GetName() == SkeletonPackage;
	}

	bool Prepare(USkeletalMesh* Mesh, TArray<UPackage*>& ToSave, TArray<FString>& Log)
	{
		if (!UsesSharedSkeleton(Mesh))
		{
			return true;
		}
		const UAnimBlueprint* Blueprint = LoadShared<UAnimBlueprint>(BlueprintPackage);
		if (!Blueprint || !Blueprint->GeneratedClass)
		{
			Log.Add(FString::Printf(TEXT("ERROR: %s is missing; restart the editor to have it made."), BlueprintPackage));
			return false;
		}
		if (Mesh->GetPostProcessAnimBlueprint().Get() == Blueprint->GeneratedClass.Get() && !Mesh->GetPhysicsAsset())
		{
			return true;
		}
		Mesh->Modify();
		Mesh->SetPostProcessAnimBlueprint(TSubclassOf<UAnimInstance>(Blueprint->GeneratedClass.Get()));
		Mesh->SetPhysicsAsset(nullptr);
		Mesh->MarkPackageDirty();
		ToSave.AddUnique(Mesh->GetOutermost());
		Log.Add(FString::Printf(TEXT("%s: own face bones, so its post process blueprint is PABP_CustomModel and it has no physics asset"), *Mesh->GetName()));
		return true;
	}
}
