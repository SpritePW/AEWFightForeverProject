#include "ModelCloth.h"
#include "EditPartMakerCore.h"

#include "AssetRegistryModule.h"
#include "ClothConfigBase.h"
#include "ClothLODData.h"
#include "ClothVertBoneData.h"
#include "ClothingAsset.h"
#include "ClothingAssetBase.h"
#include "EditorFramework/AssetImportData.h"
#include "EditorReimportHandler.h"
#include "Engine/SkeletalMesh.h"
#include "FileHelpers.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "UObject/Package.h"
#include "SkeletalMeshTypes.h"
#include "UObject/UnrealType.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "AEWModelCloth"

namespace ModelCloth
{
	namespace
	{
		constexpr int32 FileInfluences = 12;

		struct FShape
		{
			FString Bone;
			int32 Kind = 0;
			FVector Center = FVector::ZeroVector;
			FRotator Rotation = FRotator::ZeroRotator;
			FVector Size = FVector::ZeroVector;
		};

		struct FPiece
		{
			FString Name;
			FString Slot;
			TArray<TPair<FString, FString>> Settings;
			TArray<FString> Bones;
			TArray<FVector> Vertices;
			TArray<FVector> Normals;
			TArray<uint32> Indices;
			TArray<float> InverseMasses;
			TArray<TPair<uint32, TArray<float>>> Masks;
			int32 MaxBoneWeights = 0;
			int32 FixedVertices = 0;
			TArray<uint32> SelfCollision;
			TArray<FClothVertBoneData> Weights;
		};

		class FReader
		{
		public:
			explicit FReader(const TArray<uint8>& InBytes) : Bytes(InBytes) {}

			bool IsOk() const { return bOk; }

			void Raw(void* Out, int64 Size)
			{
				if (!bOk || Size < 0 || Size > Bytes.Num() - Position)
				{
					bOk = false;
					FMemory::Memzero(Out, FMath::Max<int64>(Size, 0));
					return;
				}
				FMemory::Memcpy(Out, Bytes.GetData() + Position, Size);
				Position += Size;
			}

			template <typename T>
			T Get()
			{
				T Value{};
				Raw(&Value, sizeof(T));
				return Value;
			}

			int32 Count(int64 ItemSize)
			{
				const int32 Value = Get<int32>();
				if (Value < 0 || Value * ItemSize > Bytes.Num() - Position)
				{
					bOk = false;
				}
				return bOk ? Value : 0;
			}

			FString Text()
			{
				const int32 Length = Count(1);
				TArray<ANSICHAR> Characters;
				Characters.SetNumZeroed(Length + 1);
				Raw(Characters.GetData(), Length);
				return FString(UTF8_TO_TCHAR(Characters.GetData()));
			}

			template <typename T>
			void Array(TArray<T>& Out, int32 Num)
			{
				if (!bOk || Num < 0 || Num * static_cast<int64>(sizeof(T)) > Bytes.Num() - Position)
				{
					bOk = false;
					return;
				}
				Out.SetNumUninitialized(Num);
				Raw(Out.GetData(), Num * static_cast<int64>(sizeof(T)));
			}

		private:
			const TArray<uint8>& Bytes;
			int64 Position = 0;
			bool bOk = true;
		};

		bool Read(const FString& File, TArray<FShape>& Shapes, TArray<FPiece>& Pieces)
		{
			static_assert(sizeof(FVector) == 12, "the file holds floats");
			static_assert(MAX_TOTAL_INFLUENCES >= FileInfluences, "the file holds twelve bones per point");
			TArray<uint8> Bytes;
			if (!FFileHelper::LoadFileToArray(Bytes, *File))
			{
				return false;
			}
			FReader In(Bytes);
			ANSICHAR Magic[8];
			In.Raw(Magic, 8);
			if (!In.IsOk() || FMemory::Memcmp(Magic, "AEWCLOTH", 8) != 0 || In.Get<int32>() != 1)
			{
				return false;
			}
			const int32 ShapeCount = In.Count(40);
			for (int32 Index = 0; Index < ShapeCount && In.IsOk(); ++Index)
			{
				FShape& Shape = Shapes.AddDefaulted_GetRef();
				Shape.Bone = In.Text();
				Shape.Kind = In.Get<int32>();
				Shape.Center = In.Get<FVector>();
				const FVector Rotation = In.Get<FVector>();
				Shape.Rotation = FRotator(Rotation.X, Rotation.Y, Rotation.Z);
				Shape.Size = In.Get<FVector>();
			}
			const int32 PieceCount = In.Count(40);
			for (int32 Index = 0; Index < PieceCount && In.IsOk(); ++Index)
			{
				FPiece& Piece = Pieces.AddDefaulted_GetRef();
				Piece.Name = In.Text();
				Piece.Slot = In.Text();
				const int32 SettingCount = In.Count(8);
				for (int32 Setting = 0; Setting < SettingCount; ++Setting)
				{
					const FString Key = In.Text();
					Piece.Settings.Emplace(Key, In.Text());
				}
				const int32 BoneCount = In.Count(4);
				for (int32 Bone = 0; Bone < BoneCount; ++Bone)
				{
					Piece.Bones.Add(In.Text());
				}
				const int32 Vertices = In.Count(24);
				In.Array(Piece.Vertices, Vertices);
				In.Array(Piece.Normals, Vertices);
				In.Array(Piece.Indices, In.Count(4));
				In.Array(Piece.InverseMasses, Vertices);
				const int32 MaskCount = In.Count(8);
				for (int32 Mask = 0; Mask < MaskCount; ++Mask)
				{
					TPair<uint32, TArray<float>>& Added = Piece.Masks.AddDefaulted_GetRef();
					Added.Key = In.Get<uint32>();
					In.Array(Added.Value, In.Count(4));
				}
				Piece.MaxBoneWeights = In.Get<int32>();
				Piece.FixedVertices = In.Get<int32>();
				In.Array(Piece.SelfCollision, In.Count(4));
				TArray<int32> Influences;
				TArray<uint16> BoneIndices;
				TArray<float> BoneWeights;
				In.Array(Influences, Vertices);
				In.Array(BoneIndices, Vertices * FileInfluences);
				In.Array(BoneWeights, Vertices * FileInfluences);
				if (!In.IsOk())
				{
					return false;
				}
				for (const uint32 Vertex : Piece.Indices)
				{
					if (Vertex >= static_cast<uint32>(Vertices))
					{
						return false;
					}
				}
				Piece.Weights.SetNum(Vertices);
				for (int32 Vertex = 0; Vertex < Vertices; ++Vertex)
				{
					FClothVertBoneData& Weight = Piece.Weights[Vertex];
					Weight.NumInfluences = FMath::Clamp(Influences[Vertex], 1, FileInfluences);
					for (int32 Slot = 0; Slot < FileInfluences; ++Slot)
					{
						const uint16 Bone = BoneIndices[Vertex * FileInfluences + Slot];
						Weight.BoneIndices[Slot] = Bone < BoneCount ? Bone : 0;
						Weight.BoneWeights[Slot] = BoneWeights[Vertex * FileInfluences + Slot];
					}
				}
			}
			return In.IsOk();
		}

		UPhysicsAsset* MakeShapes(USkeletalMesh* Mesh, const TArray<FShape>& Shapes, TArray<UPackage*>& ToSave)
		{
			FString Name = Mesh->GetName();
			Name.RemoveFromStart(TEXT("SK_"));
			Name = TEXT("PHYS_") + Name + TEXT("_Cloth");
			const FString PackageName = FPackageName::GetLongPackagePath(Mesh->GetOutermost()->GetName()) / Name;
			UPhysicsAsset* Asset = FPackageName::DoesPackageExist(PackageName) || FindPackage(nullptr, *PackageName)
				? LoadObject<UPhysicsAsset>(nullptr, *(PackageName + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
			if (!Asset)
			{
				Asset = NewObject<UPhysicsAsset>(CreatePackage(*PackageName), FName(*Name), RF_Public | RF_Standalone | RF_Transactional);
				FAssetRegistryModule::AssetCreated(Asset);
			}
			Asset->SkeletalBodySetups.Reset();
			Asset->ConstraintSetup.Reset();
			for (const FShape& Shape : Shapes)
			{
				const FName Bone(*Shape.Bone);
				if (Mesh->GetRefSkeleton().FindBoneIndex(Bone) == INDEX_NONE)
				{
					continue;
				}
				USkeletalBodySetup** Found = Asset->SkeletalBodySetups.FindByPredicate([Bone](const USkeletalBodySetup* Body) { return Body->BoneName == Bone; });
				USkeletalBodySetup* Body = Found ? *Found : nullptr;
				if (!Body)
				{
					Body = NewObject<USkeletalBodySetup>(Asset, NAME_None, RF_Transactional);
					Body->BoneName = Bone;
					Asset->SkeletalBodySetups.Add(Body);
				}
				if (Shape.Kind == 0)
				{
					FKSphereElem& Sphere = Body->AggGeom.SphereElems.AddDefaulted_GetRef();
					Sphere.Center = Shape.Center;
					Sphere.Radius = Shape.Size.X;
				}
				else if (Shape.Kind == 1)
				{
					FKSphylElem& Capsule = Body->AggGeom.SphylElems.AddDefaulted_GetRef();
					Capsule.Center = Shape.Center;
					Capsule.Rotation = Shape.Rotation;
					Capsule.Radius = Shape.Size.X;
					Capsule.Length = Shape.Size.Y;
				}
				else if (Shape.Kind == 2)
				{
					FKBoxElem& Box = Body->AggGeom.BoxElems.AddDefaulted_GetRef();
					Box.Center = Shape.Center;
					Box.Rotation = Shape.Rotation;
					Box.X = Shape.Size.X;
					Box.Y = Shape.Size.Y;
					Box.Z = Shape.Size.Z;
				}
			}
			for (USkeletalBodySetup* Body : Asset->SkeletalBodySetups)
			{
				Body->InvalidatePhysicsData();
				Body->CreatePhysicsMeshes();
			}
			Asset->UpdateBodySetupIndexMap();
			Asset->UpdateBoundsBodiesArray();
			Asset->MarkPackageDirty();
			ToSave.AddUnique(Asset->GetOutermost());
			return Asset;
		}

		void RemoveOld(USkeletalMesh* Mesh)
		{
			const TArray<UClothingAssetBase*> Old = Mesh->GetMeshClothingAssets();
			for (UClothingAssetBase* Cloth : Old)
			{
				if (Cloth)
				{
					Cloth->UnbindFromSkeletalMesh(Mesh);
					Cloth->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_ForceNoResetLoaders);
				}
			}
			Mesh->GetMeshClothingAssets().Reset();
		}

		bool GiveId(UClothingAssetBase* Cloth)
		{
			const FStructProperty* Property = FindFProperty<FStructProperty>(UClothingAssetBase::StaticClass(), TEXT("AssetGuid"));
			if (!Property || Property->Struct != TBaseStructure<FGuid>::Get())
			{
				return false;
			}
			*Property->ContainerPtrToValuePtr<FGuid>(Cloth) = FGuid::NewGuid();
			return true;
		}

		UClass* ConfigClass()
		{
			return FindObject<UClass>(ANY_PACKAGE, TEXT("ClothConfigNv"));
		}

		UClothConfigBase* MakeConfig(UClothingAssetCommon* Cloth, UClass* Class, const FPiece& Piece, TArray<FString>& Log)
		{
			UClothConfigBase* Config = NewObject<UClothConfigBase>(Cloth, Class, NAME_None, RF_Transactional);
			for (const TPair<FString, FString>& Setting : Piece.Settings)
			{
				FProperty* Property = Class->FindPropertyByName(FName(*Setting.Key));
				if (!Property || !Property->ImportText(*Setting.Value, Property->ContainerPtrToValuePtr<void>(Config), PPF_None, Config))
				{
					Log.Add(FString::Printf(TEXT("warning: cloth %s: setting %s wasn't understood."), *Piece.Name, *Setting.Key));
				}
			}
			return Config;
		}

		int32 FindSection(const USkeletalMesh* Mesh, const FString& Slot)
		{
			const TArray<FSkeletalMaterial>& Materials = Mesh->GetMaterials();
			const FName Name(*Slot);
			const FSkeletalMeshLODModel& Model = Mesh->GetImportedModel()->LODModels[0];
			return Model.Sections.IndexOfByPredicate([&Materials, Name](const FSkelMeshSection& Section)
			{
				return Section.ChunkedParentSectionIndex == INDEX_NONE && Materials.IsValidIndex(Section.MaterialIndex)
					&& (Materials[Section.MaterialIndex].ImportedMaterialSlotName == Name || Materials[Section.MaterialIndex].MaterialSlotName == Name);
			});
		}

		bool AttachPiece(USkeletalMesh* Mesh, UPhysicsAsset* Shapes, UClass* Config, FPiece& Piece, TArray<FString>& Log)
		{
			const int32 SectionIndex = FindSection(Mesh, Piece.Slot);
			if (SectionIndex == INDEX_NONE)
			{
				Log.Add(FString::Printf(TEXT("warning: cloth %s: the model has no material slot %s."), *Piece.Name, *Piece.Slot));
				return false;
			}
			UClothingAssetCommon* Cloth = NewObject<UClothingAssetCommon>(Mesh, MakeUniqueObjectName(Mesh, UClothingAssetCommon::StaticClass(), FName(*Piece.Name)), RF_Transactional);
			if (!GiveId(Cloth))
			{
				Log.Add(TEXT("warning: the engine's cloth has another layout than expected; the hair stays stiff."));
				return false;
			}
			Cloth->PhysicsAsset = Shapes;
			Cloth->ClothConfigs.Reset();
			Cloth->ClothConfigs.Add(Config->GetFName(), MakeConfig(Cloth, Config, Piece, Log));
			for (const FString& Bone : Piece.Bones)
			{
				Cloth->UsedBoneNames.Add(FName(*Bone));
			}
			Cloth->LodMap.Reset();
			Cloth->LodData.Reset();
			FClothLODDataCommon& Lod = Cloth->LodData.AddDefaulted_GetRef();
			FClothPhysicalMeshData& Data = Lod.PhysicalMeshData;
			Data.Vertices = MoveTemp(Piece.Vertices);
			Data.Normals = MoveTemp(Piece.Normals);
			Data.Indices = MoveTemp(Piece.Indices);
			Data.InverseMasses = MoveTemp(Piece.InverseMasses);
			Data.BoneData = MoveTemp(Piece.Weights);
			Data.MaxBoneWeights = Piece.MaxBoneWeights;
			Data.NumFixedVerts = Piece.FixedVertices;
			Data.SelfCollisionIndices = MoveTemp(Piece.SelfCollision);
			for (TPair<uint32, TArray<float>>& Mask : Piece.Masks)
			{
				FPointWeightMap& Weights = Data.WeightMaps.FindOrAdd(Mask.Key);
				Weights.Values = MoveTemp(Mask.Value);
				if (Weights.Num() > 0)
				{
					FPointWeightMap& Shown = Lod.PointWeightMaps.AddDefaulted_GetRef();
					Shown.Initialize(Weights, Mask.Key);
					Shown.Name = FName(*FString::Printf(TEXT("Mask_%u"), Mask.Key));
				}
			}
			Cloth->RefreshBoneMapping(Mesh);
			Mesh->AddClothingAsset(Cloth);
			if (!Cloth->BindToSkeletalMesh(Mesh, 0, SectionIndex, 0))
			{
				Mesh->GetMeshClothingAssets().Remove(Cloth);
				Log.Add(FString::Printf(TEXT("warning: cloth %s couldn't be attached to slot %s."), *Piece.Name, *Piece.Slot));
				return false;
			}
			int32 ClothIndex = INDEX_NONE;
			Mesh->GetMeshClothingAssets().Find(Cloth, ClothIndex);
			FSkeletalMeshLODModel& Model = Mesh->GetImportedModel()->LODModels[0];
			FSkelMeshSourceSectionUserData& UserData = Model.UserSectionsData.FindOrAdd(Model.Sections[SectionIndex].OriginalDataSectionIndex);
			UserData.CorrespondClothAssetIndex = static_cast<int16>(ClothIndex);
			UserData.ClothingData.AssetGuid = Cloth->GetAssetGuid();
			UserData.ClothingData.AssetLodIndex = 0;
			return true;
		}

		void Notify(const FText& Text, bool bGood)
		{
			FNotificationInfo Info(Text);
			Info.ExpireDuration = 6.f;
			if (TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info))
			{
				Item->SetCompletionState(bGood ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
			}
		}

		void AfterReimport(UObject* Object, bool bSuccess)
		{
			USkeletalMesh* Mesh = Cast<USkeletalMesh>(Object);
			if (!bSuccess || !Mesh || !Mesh->GetAssetImportData())
			{
				return;
			}
			const FString File = FileFor(Mesh->GetAssetImportData()->GetFirstFilename());
			if (File.IsEmpty())
			{
				return;
			}
			TArray<UPackage*> ToSave;
			TArray<FString> Log;
			const bool bGood = Attach(Mesh, File, ToSave, Log);
			for (const FString& Line : Log)
			{
				UE_LOG(LogAEWEditPartMaker, Display, TEXT("%s"), *Line);
			}
			UEditorLoadingAndSavingUtils::SavePackages(ToSave, true);
			Notify(bGood ? FText::Format(LOCTEXT("Attached", "{0}: hair and cloth attached, model saved."), FText::FromString(Mesh->GetName()))
				: FText::Format(LOCTEXT("NotAttached", "{0}: not all hair and cloth could be attached, see the Output Log."), FText::FromString(Mesh->GetName())), bGood);
		}

		FDelegateHandle Reimported;
	}

	FString FileFor(const FString& FbxFile)
	{
		const FString File = FPaths::GetPath(FbxFile) / (FPaths::GetBaseFilename(FbxFile) + TEXT("_cloth.bin"));
		return !FbxFile.IsEmpty() && FPaths::FileExists(File) ? File : FString();
	}

	bool Attach(USkeletalMesh* Mesh, const FString& File, TArray<UPackage*>& ToSave, TArray<FString>& Log)
	{
		TArray<FShape> Shapes;
		TArray<FPiece> Pieces;
		if (!Mesh || !Mesh->GetImportedModel() || Mesh->GetImportedModel()->LODModels.Num() == 0)
		{
			return false;
		}
		if (!Read(File, Shapes, Pieces))
		{
			Log.Add(FString::Printf(TEXT("warning: %s couldn't be read; the hair stays stiff."), *File));
			return false;
		}
		UClass* Config = ConfigClass();
		if (!Config || !Config->IsChildOf(UClothConfigBase::StaticClass()))
		{
			Log.Add(TEXT("warning: the engine's cloth settings weren't found; the hair stays stiff."));
			return false;
		}
		int32 Attached = 0;
		{
			FScopedSkeletalMeshPostEditChange Scope(Mesh);
			Mesh->Modify();
			RemoveOld(Mesh);
			UPhysicsAsset* Physics = MakeShapes(Mesh, Shapes, ToSave);
			for (FPiece& Piece : Pieces)
			{
				Attached += AttachPiece(Mesh, Physics, Config, Piece, Log) ? 1 : 0;
			}
		}
		Mesh->MarkPackageDirty();
		ToSave.AddUnique(Mesh->GetOutermost());
		Log.Add(FString::Printf(TEXT("hair and cloth: %d of %d pieces attached, %d body shapes to collide with."), Attached, Pieces.Num(), Shapes.Num()));
		return Attached == Pieces.Num();
	}

	void Startup()
	{
		if (!Reimported.IsValid())
		{
			Reimported = FReimportManager::Instance()->OnPostReimport().AddStatic(&AfterReimport);
		}
	}

	void Shutdown()
	{
		if (Reimported.IsValid() && !IsEngineExitRequested())
		{
			FReimportManager::Instance()->OnPostReimport().Remove(Reimported);
		}
		Reimported.Reset();
	}
}

#undef LOCTEXT_NAMESPACE
