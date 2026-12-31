#include "NewModelImporter.h"
#include "CustomModel.h"
#include "EditPartMakerCore.h"
#include "EditPartMakerSettings.h"
#include "SkinHairMatch.h"
#include "ModelCloth.h"
#include "AEWTableUtils.h"

#include "Animation/Skeleton.h"
#include "AssetImportTask.h"
#include "AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SubsurfaceProfile.h"
#include "Engine/Texture2D.h"
#include "Factories/FbxFactory.h"
#include "Factories/FbxImportUI.h"
#include "Factories/FbxSkeletalMeshImportData.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "Modules/ModuleManager.h"
#include "ObjectTools.h"
#include "ReferenceSkeleton.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include <initializer_list>

#define LOCTEXT_NAMESPACE "AEWNewModelImporter"

namespace NewModelImporter
{
	namespace
	{
		const TCHAR* GameSkeletonPath = TEXT("/Game/GameData/Resources/Models/WrestlerData/Elite_Roster_Base_Male/SKEL_Elite_Roster_Base_Male.SKEL_Elite_Roster_Base_Male");
		const TCHAR* OwnSkeletonPath = TEXT("/Game/GameData/Resources/Models/Create/Chara/CustomModel/SKEL_CustomModel.SKEL_CustomModel");
		const TCHAR* GameMaterials = TEXT("/Game/GameData/Resources/Models/WrestlerData/_Common/Material/");
		const TCHAR* GameTextures = TEXT("/Game/GameData/Resources/Models/WrestlerData/_Common/Texture/");

		enum class EMap : uint8
		{
			Color,
			Normal,
			Orm,
			Occlusion,
			Roughness,
			Metallic,
			Blood,
			PupilColor,
			PupilMask,
			Ignored
		};

		enum class EKind : uint8
		{
			Standard,
			CutOut,
			Skin,
			Hair,
			Lash,
			Eye
		};

		struct FTextureSet
		{
			TMap<EMap, FString> Files;
			TMap<EMap, UTexture2D*> Textures;
			bool bSeeThrough = false;
			bool bUsed = false;
			bool bImported = false;
		};

		FString CleanName(const FString& In)
		{
			FString Out;
			for (const TCHAR Char : In)
			{
				Out.AppendChar(FChar::IsAlnum(Char) || Char == TEXT('_') || Char == TEXT('-') ? Char : TEXT('_'));
			}
			return Out;
		}

		FString SlotKey(const FString& In)
		{
			FString Key = CleanName(In).ToLower().Replace(TEXT("-"), TEXT("_"));
			for (const TCHAR* Prefix : { TEXT("mi_"), TEXT("mat_"), TEXT("mt_"), TEXT("m_"), TEXT("material_") })
			{
				if (Key.Len() > FCString::Strlen(Prefix) && Key.RemoveFromStart(Prefix))
				{
					break;
				}
			}
			int32 Underscore = INDEX_NONE;
			if (Key.FindLastChar(TEXT('_'), Underscore) && Underscore > 0 && Key.Len() - Underscore == 4 && Key.Mid(Underscore + 1).IsNumeric())
			{
				Key.LeftInline(Underscore);
			}
			Key.RemoveFromEnd(TEXT("_alpha"));
			return Key;
		}

		EMap SplitTextureName(const FString& File, FString& OutKey)
		{
			struct FEnding
			{
				const TCHAR* Text;
				EMap Map;
			};
			static const FEnding Endings[] =
			{
				{ TEXT("_nrm_orm"), EMap::Orm }, { TEXT("_occlusionroughnessmetallic"), EMap::Orm }, { TEXT("_orms"), EMap::Orm }, { TEXT("_orm"), EMap::Orm },
				{ TEXT("_normal_directx"), EMap::Normal }, { TEXT("_normaldx"), EMap::Normal }, { TEXT("_normals"), EMap::Normal }, { TEXT("_normal"), EMap::Normal }, { TEXT("_norm"), EMap::Normal }, { TEXT("_nrm"), EMap::Normal }, { TEXT("_nml"), EMap::Normal }, { TEXT("_nor"), EMap::Normal }, { TEXT("_n"), EMap::Normal },
				{ TEXT("_pupil_msk"), EMap::PupilMask }, { TEXT("_pupil_mask"), EMap::PupilMask }, { TEXT("_pupil_color"), EMap::PupilColor }, { TEXT("_pupil_col"), EMap::PupilColor }, { TEXT("_pupil"), EMap::PupilColor },
				{ TEXT("_ambientocclusion"), EMap::Occlusion }, { TEXT("_ambient_occlusion"), EMap::Occlusion }, { TEXT("_occlusion"), EMap::Occlusion }, { TEXT("_ao"), EMap::Occlusion },
				{ TEXT("_roughness"), EMap::Roughness }, { TEXT("_rough"), EMap::Roughness }, { TEXT("_rgh"), EMap::Roughness },
				{ TEXT("_metallic"), EMap::Metallic }, { TEXT("_metalness"), EMap::Metallic }, { TEXT("_metal"), EMap::Metallic }, { TEXT("_mtl"), EMap::Metallic },
				{ TEXT("_blood_2k_models"), EMap::Blood }, { TEXT("_blood"), EMap::Blood },
				{ TEXT("_basecolor"), EMap::Color }, { TEXT("_base_color"), EMap::Color }, { TEXT("_basecolour"), EMap::Color }, { TEXT("_color"), EMap::Color }, { TEXT("_colour"), EMap::Color }, { TEXT("_albedo"), EMap::Color }, { TEXT("_diffuse"), EMap::Color }, { TEXT("_diff"), EMap::Color }, { TEXT("_dif"), EMap::Color }, { TEXT("_col"), EMap::Color }, { TEXT("_bc"), EMap::Color }, { TEXT("_d"), EMap::Color }, { TEXT("_c"), EMap::Color },
				{ TEXT("_height"), EMap::Ignored }, { TEXT("_displacement"), EMap::Ignored }, { TEXT("_disp"), EMap::Ignored }, { TEXT("_emissive"), EMap::Ignored }, { TEXT("_emission"), EMap::Ignored }, { TEXT("_opacity"), EMap::Ignored }, { TEXT("_specular"), EMap::Ignored }, { TEXT("_spec"), EMap::Ignored }, { TEXT("_gloss"), EMap::Ignored }, { TEXT("_glossiness"), EMap::Ignored }, { TEXT("_preview"), EMap::Ignored }, { TEXT("_thumb"), EMap::Ignored }, { TEXT("_opengl"), EMap::Ignored }, { TEXT("_normalgl"), EMap::Ignored },
			};
			FString Name = CleanName(FPaths::GetBaseFilename(File)).ToLower().Replace(TEXT("-"), TEXT("_"));
			for (const TCHAR* Prefix : { TEXT("t_"), TEXT("tex_") })
			{
				if (Name.RemoveFromStart(Prefix))
				{
					break;
				}
			}
			for (const FEnding& Ending : Endings)
			{
				if (Name.Len() > FCString::Strlen(Ending.Text) && Name.RemoveFromEnd(Ending.Text))
				{
					OutKey = SlotKey(Name);
					return Ending.Map;
				}
			}
			OutKey = SlotKey(Name);
			return EMap::Color;
		}

		TArray<FString> Words(const FString& Key)
		{
			TArray<FString> Out;
			Key.ParseIntoArray(Out, TEXT("_"), true);
			for (FString& Word : Out)
			{
				while (Word.Len() > 1 && FChar::IsDigit(Word[Word.Len() - 1]))
				{
					Word.LeftChopInline(1);
				}
			}
			return Out;
		}

		bool AnyWord(const TArray<FString>& In, std::initializer_list<const TCHAR*> List)
		{
			for (const FString& Word : In)
			{
				for (const TCHAR* Entry : List)
				{
					if (Word == Entry)
					{
						return true;
					}
				}
			}
			return false;
		}

		bool OnlyWords(const TArray<FString>& In, std::initializer_list<const TCHAR*> List)
		{
			bool bFound = false;
			for (const FString& Word : In)
			{
				if (Word.IsNumeric() || AnyWord({ Word }, { TEXT("l"), TEXT("r"), TEXT("left"), TEXT("right"), TEXT("upper"), TEXT("lower"), TEXT("top"), TEXT("bottom") }))
				{
					continue;
				}
				if (!AnyWord({ Word }, List))
				{
					return false;
				}
				bFound = true;
			}
			return bFound;
		}

		EKind FindKind(const FString& Key, const FTextureSet* Set)
		{
			const TArray<FString> Parts = Words(Key);
			const bool bSeeThrough = Set && Set->bSeeThrough;
			if (AnyWord(Parts, { TEXT("eyelash"), TEXT("eyelashes"), TEXT("lash"), TEXT("lashes"), TEXT("eyebrow"), TEXT("eyebrows"), TEXT("overlay") }))
			{
				return EKind::Lash;
			}
			if (OnlyWords(Parts, { TEXT("eye"), TEXT("eyes"), TEXT("eyeball"), TEXT("eyeballs"), TEXT("iris"), TEXT("cornea"), TEXT("sclera") }))
			{
				return EKind::Eye;
			}
			if (OnlyWords(Parts, { TEXT("body"), TEXT("head"), TEXT("face"), TEXT("skin"), TEXT("neck"), TEXT("torso"), TEXT("arm"), TEXT("arms"), TEXT("leg"), TEXT("legs"), TEXT("hand"), TEXT("hands"), TEXT("foot"), TEXT("feet"), TEXT("ear"), TEXT("ears"), TEXT("teeth"), TEXT("tongue"), TEXT("mouth"), TEXT("mouthbag"), TEXT("gums"), TEXT("caruncle"), TEXT("eye") }))
			{
				return EKind::Skin;
			}
			if (AnyWord(Parts, { TEXT("hair"), TEXT("hairs"), TEXT("ponytail"), TEXT("ponytails"), TEXT("pigtail"), TEXT("pigtails"), TEXT("bangs"), TEXT("fringe"), TEXT("braid"), TEXT("braids"), TEXT("beard"), TEXT("mustache"), TEXT("moustache") })
				&& (bSeeThrough || Parts.Num() == 1))
			{
				return EKind::Hair;
			}
			return bSeeThrough ? EKind::CutOut : EKind::Standard;
		}

		const TCHAR* KindName(EKind Kind)
		{
			switch (Kind)
			{
			case EKind::CutOut: return TEXT("see-through");
			case EKind::Skin: return TEXT("skin");
			case EKind::Hair: return TEXT("hair");
			case EKind::Lash: return TEXT("eyelashes");
			case EKind::Eye: return TEXT("eye");
			default: return TEXT("clothing");
			}
		}

		float BoneDistance(const FReferenceSkeleton& Bones, const TCHAR* From, const TCHAR* To)
		{
			const auto Place = [&Bones](const TCHAR* Name, FVector& Out)
			{
				int32 Index = Bones.FindRawBoneIndex(Name);
				if (Index == INDEX_NONE)
				{
					return false;
				}
				FTransform Transform = FTransform::Identity;
				for (; Index != INDEX_NONE; Index = Bones.GetRawParentIndex(Index))
				{
					Transform = Transform * Bones.GetRawRefBonePose()[Index];
				}
				Out = Transform.GetLocation();
				return true;
			};
			FVector A;
			FVector B;
			return Place(From, A) && Place(To, B) ? FVector::Dist(A, B) : -1.f;
		}

		class FImporter
		{
		public:
			FImporter(FResult& InResult, TArray<FString>& InLog) : Result(InResult), Log(InLog) {}

			bool Run(const FString& FbxFile);

		private:
			void Add(const FString& Line) { Log.Add(Line); }
			void Warn(const FString& Line) { Log.AddUnique(TEXT("warning: ") + Line); }

			TArray<UObject*> ImportFile(const FString& File, const FString& Folder, const FString& Name, UFactory* Factory, UObject* Options);
			USkeletalMesh* ImportMesh(const FString& FbxFile);
			bool CheckFace(USkeletalMesh* Mesh);
			void FindTextures(const FString& FbxFile);
			FTextureSet* FindSet(const FString& Key);
			void ImportSet(const FString& Key, FTextureSet& Set);
			UTexture2D* ImportTexture(const FString& File, EMap Map, bool& bOutSeeThrough);
			bool ReadGray(const FString& File, TArray64<uint8>& Out, int32& Width, int32& Height);
			UTexture2D* PackOrm(const FString& Key, const FTextureSet& Set);
			UTexture2D* FlatOrm(uint8 Roughness);
			UTexture2D* NewTexture(const FString& Name, int32 Width, int32 Height, const TArray<uint8>& Pixels, TextureCompressionSettings Compression, bool bColor);
			UTexture* GameTexture(const TCHAR* Name);
			UMaterialInstanceConstant* MakeMaterial(const FString& Key, EKind Kind, bool bPaintedHair, const FTextureSet* Set);
			bool HasPaint(const USkeletalMesh* Mesh, int32 MaterialIndex) const;

			FResult& Result;
			TArray<FString>& Log;
			TMap<FString, FTextureSet> Sets;
			TMap<FString, UMaterialInstanceConstant*> Made;
			int32 TextureCount = 0;
		};

		TArray<UObject*> FImporter::ImportFile(const FString& File, const FString& Folder, const FString& Name, UFactory* Factory, UObject* Options)
		{
			TStrongObjectPtr<UAssetImportTask> Task(NewObject<UAssetImportTask>());
			Task->Filename = File;
			Task->DestinationPath = Folder;
			Task->DestinationName = Name;
			Task->bAutomated = true;
			Task->bReplaceExisting = false;
			Task->bSave = false;
			Task->Factory = Factory;
			Task->Options = Options;
			FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().ImportAssetTasks({ Task.Get() });
			TArray<UObject*> Out;
			for (const FString& Path : Task->ImportedObjectPaths)
			{
				if (UObject* Object = StaticFindObject(UObject::StaticClass(), nullptr, *Path))
				{
					Out.Add(Object);
					Result.Packages.AddUnique(Object->GetOutermost());
				}
			}
			return Out;
		}

		USkeletalMesh* FImporter::ImportMesh(const FString& FbxFile)
		{
			USkeleton* Skeleton = LoadObject<USkeleton>(nullptr, GameSkeletonPath);
			if (!Skeleton)
			{
				Add(TEXT("ERROR: SKEL_Elite_Roster_Base_Male is missing in this project."));
				return nullptr;
			}
			UPackage* SkeletonPackage = Skeleton->GetOutermost();
			const bool bWasDirty = SkeletonPackage->IsDirty();

			TStrongObjectPtr<UFbxFactory> Factory(NewObject<UFbxFactory>());
			TStrongObjectPtr<UFbxImportUI> Options(NewObject<UFbxImportUI>());
			Options->bAutomatedImportShouldDetectType = false;
			Options->MeshTypeToImport = FBXIT_SkeletalMesh;
			Options->OriginalImportType = FBXIT_SkeletalMesh;
			Options->bImportAsSkeletal = true;
			Options->bImportMesh = true;
			Options->bImportAnimations = false;
			Options->bImportMaterials = false;
			Options->bImportTextures = false;
			Options->bCreatePhysicsAsset = false;
			Options->PhysicsAsset = nullptr;
			Options->Skeleton = Skeleton;
			UFbxSkeletalMeshImportData* MeshOptions = Options->SkeletalMeshImportData;
			MeshOptions->ImportContentType = FBXICT_All;
			MeshOptions->VertexColorImportOption = EVertexColorImportOption::Replace;
			MeshOptions->NormalImportMethod = FBXNIM_ImportNormals;
			MeshOptions->bUpdateSkeletonReferencePose = false;
			MeshOptions->bUseT0AsRefPose = false;
			MeshOptions->bImportMorphTargets = true;
			MeshOptions->bImportMeshLODs = false;

			USkeletalMesh* Mesh = nullptr;
			int32 Count = 0;
			for (UObject* Object : ImportFile(FbxFile, Result.Folder, TEXT("SK_") + Result.Name, Factory.Get(), Options.Get()))
			{
				if (USkeletalMesh* Candidate = Cast<USkeletalMesh>(Object))
				{
					Mesh = Mesh ? Mesh : Candidate;
					++Count;
				}
			}
			SkeletonPackage->SetDirtyFlag(bWasDirty);
			if (!Mesh)
			{
				Add(TEXT("ERROR: Unreal couldn't import a rigged model from this file; see the Output Log."));
				return nullptr;
			}
			if (Count > 1)
			{
				Warn(FString::Printf(TEXT("the file holds %d separate models; only %s is used. Put all meshes on one armature."), Count, *Mesh->GetName()));
			}
			return Mesh;
		}

		bool FImporter::CheckFace(USkeletalMesh* Mesh)
		{
			const FReferenceSkeleton& Bones = Mesh->GetRefSkeleton();
			TArray<FString> Missing;
			for (const TCHAR* Name : { TEXT("J_Hips"), TEXT("J_Spine1"), TEXT("J_Head"), TEXT("J_Wrist_L"), TEXT("J_Wrist_R"), TEXT("J_Foot_L"), TEXT("J_Foot_R") })
			{
				if (Bones.FindRawBoneIndex(Name) == INDEX_NONE)
				{
					Missing.Add(Name);
				}
			}
			if (Missing.Num() == 7)
			{
				Add(TEXT("ERROR: the model isn't on the AEW skeleton. Rig it in Blender with the AEW Rigger first."));
				return false;
			}
			if (Missing.Num() > 0)
			{
				Warn(TEXT("bones missing in the model: ") + FString::Join(Missing, TEXT(", ")));
			}

			const float Eye = BoneDistance(Bones, TEXT("N_Eye_L"), TEXT("J_Head"));
			const float Jaw = BoneDistance(Bones, TEXT("N_Jaw"), TEXT("J_Head"));
			const float Eyes = BoneDistance(Bones, TEXT("N_Eye_L"), TEXT("N_Eye_R"));
			const auto Is = [Eye, Jaw, Eyes](float GameEye, float GameJaw, float GameEyes)
			{
				return FMath::IsNearlyEqual(Eye, GameEye, 0.05f) && FMath::IsNearlyEqual(Jaw, GameJaw, 0.05f) && FMath::IsNearlyEqual(Eyes, GameEyes, 0.05f);
			};
			if (Eye < 0.f || Jaw < 0.f || Eyes < 0.f)
			{
				Result.Face = EFace::None;
				Add(TEXT("no face bones: a normal part on the game's skeleton."));
				return true;
			}
			if (Is(10.0922f, 2.1172f, 7.5134f))
			{
				Result.Face = EFace::GameFemale;
				Add(TEXT("face bones of the game's created women: a normal part on the game's skeleton."));
				return true;
			}
			if (Is(12.899f, 5.2243f, 7.5452f))
			{
				Result.Face = EFace::GameMale;
				Add(TEXT("face bones of the game's created men: a normal part on the game's skeleton."));
				return true;
			}

			Result.Face = EFace::Own;
			USkeleton* Skeleton = LoadObject<USkeleton>(nullptr, OwnSkeletonPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Skeleton)
			{
				Add(TEXT("ERROR: the model has its own face bones, but SKEL_CustomModel is missing; restart the editor to have it made."));
				return false;
			}
			UPackage* SkeletonPackage = Skeleton->GetOutermost();
			const bool bWasDirty = SkeletonPackage->IsDirty();
			if (!Skeleton->MergeAllBonesToBoneTree(Mesh))
			{
				Add(TEXT("ERROR: the model's bones don't fit SKEL_CustomModel."));
				return false;
			}
			SkeletonPackage->SetDirtyFlag(bWasDirty);
			Mesh->SetSkeleton(Skeleton);
			Add(TEXT("own face bones: put on SKEL_CustomModel. The game needs an Essentials that has it."));
			return CustomModel::Prepare(Mesh, Result.Packages, Log);
		}

		void FImporter::FindTextures(const FString& FbxFile)
		{
			const FString Base = FPaths::GetPath(FbxFile);
			TArray<FString> Folders = { Base / (FPaths::GetBaseFilename(FbxFile) + TEXT("_textures")), Base / TEXT("textures"), Base };
			for (const FString& Folder : Folders)
			{
				TArray<FString> Files;
				for (const TCHAR* Extension : { TEXT("png"), TEXT("tga"), TEXT("jpg"), TEXT("jpeg"), TEXT("bmp") })
				{
					TArray<FString> Found;
					IFileManager::Get().FindFiles(Found, *(Folder / (FString(TEXT("*.")) + Extension)), true, false);
					Files.Append(Found);
				}
				if (Files.Num() == 0)
				{
					continue;
				}
				Files.Sort();
				for (const FString& File : Files)
				{
					FString Key;
					const EMap Map = SplitTextureName(File, Key);
					if (Map != EMap::Ignored)
					{
						Sets.FindOrAdd(Key).Files.FindOrAdd(Map, Folder / File);
					}
				}
				Add(FString::Printf(TEXT("%d texture files in %s"), Files.Num(), *Folder));
				return;
			}
			Warn(TEXT("no textures found: put them in a folder called textures next to the FBX, named after the material slots: top_color.png, top_nrm.png, top_orm.png."));
		}

		FTextureSet* FImporter::FindSet(const FString& Key)
		{
			if (FTextureSet* Exact = Sets.Find(Key))
			{
				return Exact;
			}
			FTextureSet* Best = nullptr;
			int32 BestLength = 0;
			for (TPair<FString, FTextureSet>& Pair : Sets)
			{
				const bool bFits = Key.StartsWith(Pair.Key + TEXT("_")) || Key.EndsWith(TEXT("_") + Pair.Key) || Pair.Key.EndsWith(TEXT("_") + Key);
				const int32 Length = FMath::Min(Pair.Key.Len(), Key.Len());
				if (Pair.Value.Files.Contains(EMap::Color) && bFits && Length > BestLength)
				{
					Best = &Pair.Value;
					BestLength = Length;
				}
			}
			return Best;
		}

		UTexture2D* FImporter::ImportTexture(const FString& File, EMap Map, bool& bOutSeeThrough)
		{
			UTexture2D* Texture = nullptr;
			for (UObject* Object : ImportFile(File, Result.Folder / TEXT("Textures"), CleanName(FPaths::GetBaseFilename(File)), nullptr, nullptr))
			{
				Texture = Texture ? Texture : Cast<UTexture2D>(Object);
			}
			if (!Texture)
			{
				Warn(TEXT("couldn't import ") + FPaths::GetCleanFilename(File));
				return nullptr;
			}
			++TextureCount;

			const bool bColor = Map == EMap::Color || Map == EMap::PupilColor;
			bOutSeeThrough = false;
			if (bColor && Texture->Source.GetFormat() == TSF_BGRA8)
			{
				TArray64<uint8> Pixels;
				if (Texture->Source.GetMipData(Pixels, 0))
				{
					int64 Clear = 0;
					int64 Tested = 0;
					for (int64 Pixel = 3; Pixel < Pixels.Num(); Pixel += 4 * 7)
					{
						Clear += Pixels[Pixel] < 200 ? 1 : 0;
						++Tested;
					}
					bOutSeeThrough = Clear * 200 > Tested;
				}
			}
			Texture->PreEditChange(nullptr);
			Texture->CompressionSettings = Map == EMap::Normal ? TC_Normalmap : bColor ? TC_Default : TC_Masks;
			Texture->SRGB = bColor;
			Texture->CompressionNoAlpha = bColor && !bOutSeeThrough;
			Texture->PostEditChange();
			Texture->MarkPackageDirty();
			return Texture;
		}

		UTexture2D* FImporter::NewTexture(const FString& Name, int32 Width, int32 Height, const TArray<uint8>& Pixels, TextureCompressionSettings Compression, bool bColor)
		{
			const FString PackageName = Result.Folder / TEXT("Textures") / Name;
			UPackage* Package = CreatePackage(*PackageName);
			UTexture2D* Texture = NewObject<UTexture2D>(Package, FName(*Name), RF_Public | RF_Standalone | RF_Transactional);
			Texture->PreEditChange(nullptr);
			Texture->Source.Init(Width, Height, 1, 1, TSF_BGRA8, Pixels.GetData());
			Texture->CompressionSettings = Compression;
			Texture->SRGB = bColor;
			Texture->CompressionNoAlpha = true;
			Texture->PostEditChange();
			FAssetRegistryModule::AssetCreated(Texture);
			Package->MarkPackageDirty();
			Result.Packages.AddUnique(Package);
			return Texture;
		}

		UTexture2D* FImporter::FlatOrm(uint8 Roughness)
		{
			const FString Name = FString::Printf(TEXT("flat_rough%d_orm"), Roughness);
			if (UTexture2D* Existing = FindObject<UTexture2D>(nullptr, *(Result.Folder / TEXT("Textures") / Name + TEXT(".") + Name)))
			{
				return Existing;
			}
			TArray<uint8> Pixels;
			for (int32 Pixel = 0; Pixel < 16; ++Pixel)
			{
				Pixels.Append({ 0, Roughness, 255, 255 });
			}
			return NewTexture(Name, 4, 4, Pixels, TC_Masks, false);
		}

		bool FImporter::ReadGray(const FString& File, TArray64<uint8>& Out, int32& Width, int32& Height)
		{
			TArray<uint8> Bytes;
			if (!FFileHelper::LoadFileToArray(Bytes, *File))
			{
				return false;
			}
			IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>("ImageWrapper");
			const EImageFormat Format = Module.DetectImageFormat(Bytes.GetData(), Bytes.Num());
			const TSharedPtr<IImageWrapper> Image = Format == EImageFormat::Invalid ? nullptr : Module.CreateImageWrapper(Format);
			TArray64<uint8> Pixels;
			if (!Image.IsValid() || !Image->SetCompressed(Bytes.GetData(), Bytes.Num()) || !Image->GetRaw(ERGBFormat::BGRA, 8, Pixels))
			{
				Warn(FPaths::GetCleanFilename(File) + TEXT(" can't be packed; save it as an 8 bit PNG."));
				return false;
			}
			Width = Image->GetWidth();
			Height = Image->GetHeight();
			Out.SetNumUninitialized(static_cast<int64>(Width) * Height);
			for (int64 Pixel = 0; Pixel < Out.Num(); ++Pixel)
			{
				Out[Pixel] = Pixels[Pixel * 4 + 1];
			}
			return true;
		}

		UTexture2D* FImporter::PackOrm(const FString& Key, const FTextureSet& Set)
		{
			const EMap Maps[3] = { EMap::Occlusion, EMap::Roughness, EMap::Metallic };
			const uint8 Defaults[3] = { 255, 160, 0 };
			TArray64<uint8> Values[3];
			int32 Widths[3] = { 0, 0, 0 };
			int32 Heights[3] = { 0, 0, 0 };
			int32 Width = 0;
			int32 Height = 0;
			for (int32 Channel = 0; Channel < 3; ++Channel)
			{
				const FString* File = Set.Files.Find(Maps[Channel]);
				if (File && ReadGray(*File, Values[Channel], Widths[Channel], Heights[Channel]))
				{
					Width = FMath::Max(Width, Widths[Channel]);
					Height = FMath::Max(Height, Heights[Channel]);
				}
			}
			if (Width == 0 || Height == 0)
			{
				return nullptr;
			}
			TArray<uint8> Pixels;
			Pixels.SetNumUninitialized(Width * Height * 4);
			for (int32 Y = 0; Y < Height; ++Y)
			{
				for (int32 X = 0; X < Width; ++X)
				{
					uint8* Pixel = &Pixels[(Y * Width + X) * 4];
					for (int32 Channel = 0; Channel < 3; ++Channel)
					{
						Pixel[2 - Channel] = Values[Channel].Num() == 0 ? Defaults[Channel]
							: Values[Channel][static_cast<int64>(Y * Heights[Channel] / Height) * Widths[Channel] + X * Widths[Channel] / Width];
					}
					Pixel[3] = 255;
				}
			}
			return NewTexture(Key + TEXT("_orm"), Width, Height, Pixels, TC_Masks, false);
		}

		void FImporter::ImportSet(const FString& Key, FTextureSet& Set)
		{
			Set.bUsed = true;
			if (Set.bImported)
			{
				return;
			}
			Set.bImported = true;
			for (const TPair<EMap, FString>& Pair : Set.Files)
			{
				if (Pair.Key == EMap::Occlusion || Pair.Key == EMap::Roughness || Pair.Key == EMap::Metallic)
				{
					continue;
				}
				bool bSeeThrough = false;
				if (UTexture2D* Texture = ImportTexture(Pair.Value, Pair.Key, bSeeThrough))
				{
					Set.Textures.Add(Pair.Key, Texture);
					Set.bSeeThrough |= Pair.Key == EMap::Color && bSeeThrough;
				}
			}
			if (!Set.Textures.Contains(EMap::Orm))
			{
				if (UTexture2D* Packed = PackOrm(Key, Set))
				{
					Set.Textures.Add(EMap::Orm, Packed);
				}
			}
		}

		UTexture* FImporter::GameTexture(const TCHAR* Name)
		{
			UTexture* Texture = LoadObject<UTexture>(nullptr, *(FString(GameTextures) + Name + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Texture)
			{
				Warn(FString::Printf(TEXT("the game's texture %s is missing in this project."), Name));
			}
			return Texture;
		}

		bool FImporter::HasPaint(const USkeletalMesh* Mesh, int32 MaterialIndex) const
		{
			const FSkeletalMeshModel* Model = Mesh->GetImportedModel();
			if (!Mesh->GetHasVertexColors() || !Model || Model->LODModels.Num() == 0)
			{
				return false;
			}
			for (const FSkelMeshSection& Section : Model->LODModels[0].Sections)
			{
				if (Section.MaterialIndex != MaterialIndex)
				{
					continue;
				}
				for (const FSoftSkinVertex& Vertex : Section.SoftVertices)
				{
					if (Vertex.Color.R < 250 || Vertex.Color.G < 250 || Vertex.Color.B < 250)
					{
						return true;
					}
				}
			}
			return false;
		}

		UMaterialInstanceConstant* FImporter::MakeMaterial(const FString& Key, EKind Kind, bool bPaintedHair, const FTextureSet* Set)
		{
			const auto Find = [Set](EMap Map) -> UTexture*
			{
				UTexture2D* const* Texture = Set ? Set->Textures.Find(Map) : nullptr;
				return Texture ? *Texture : nullptr;
			};
			const bool bPupil = Kind == EKind::Eye && Find(EMap::PupilColor) && Find(EMap::PupilMask);
			const TCHAR* ParentName = TEXT("MM_Char_Standard");
			switch (Kind)
			{
			case EKind::CutOut: ParentName = TEXT("MM_Char_CutOutAlpha"); break;
			case EKind::Skin: ParentName = TEXT("MM_Char_Skin"); break;
			case EKind::Hair: ParentName = bPaintedHair ? TEXT("MM_Hair_2") : TEXT("MM_Hair"); break;
			case EKind::Lash: ParentName = TEXT("MM_Char_Translucent"); break;
			case EKind::Eye: ParentName = bPupil ? TEXT("MM_Eye") : TEXT("MM_Char_Standard"); break;
			default: break;
			}
			UMaterialInterface* Parent = LoadObject<UMaterialInterface>(nullptr, *(FString(GameMaterials) + ParentName + TEXT(".") + ParentName), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Parent)
			{
				Add(FString::Printf(TEXT("ERROR: the game's material %s is missing in this project; slot %s stays empty."), ParentName, *Key));
				return nullptr;
			}

			const FString Name = TEXT("mi_") + Key;
			UPackage* Package = CreatePackage(*(Result.Folder / TEXT("Materials") / Name));
			UMaterialInstanceConstant* Instance = NewObject<UMaterialInstanceConstant>(Package, FName(*Name), RF_Public | RF_Standalone | RF_Transactional);
			Instance->SetParentEditorOnly(Parent, false);
			const auto SetTexture = [Instance](const TCHAR* Parameter, UTexture* Texture)
			{
				if (Texture)
				{
					Instance->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(Parameter), Texture);
				}
			};
			const auto SetNumber = [Instance](const TCHAR* Parameter, float Value)
			{
				Instance->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(Parameter), Value);
			};

			UTexture* Color = Find(EMap::Color);
			if (!Color)
			{
				Warn(FString::Printf(TEXT("slot %s has no color texture; it stays white. Name it %s_color.png."), *Key, *Key));
				Color = GameTexture(TEXT("dummy_white"));
			}
			UTexture* Normal = Find(EMap::Normal);
			Normal = Normal ? Normal : GameTexture(TEXT("dummy_normal"));
			UTexture* Orm = Find(EMap::Orm);
			if (!Orm && Kind != EKind::Lash)
			{
				Orm = FlatOrm(Kind == EKind::Eye ? 40 : Kind == EKind::Skin ? 140 : 170);
			}

			if (Kind == EKind::CutOut || Kind == EKind::Hair)
			{
				SetTexture(TEXT("BaseColor w/Alpha"), Color);
				SetTexture(TEXT("Normal"), Normal);
				SetTexture(Kind == EKind::Hair ? TEXT("aO/Roughness/Metallic/Specular") : TEXT("aO/Roughness/Metallic"), Orm);
				if (Kind == EKind::Hair)
				{
					SetNumber(TEXT("Roughness"), 1.2f);
					SetNumber(TEXT("OpacityParam"), 1.2f);
				}
			}
			else if (Kind == EKind::Skin)
			{
				SetTexture(TEXT("Base_color"), Color);
				SetTexture(TEXT("Normal"), Normal);
				SetTexture(TEXT("ORMS"), Orm);
				SetTexture(TEXT("Blood_Mask"), Find(EMap::Blood) ? Find(EMap::Blood) : GameTexture(TEXT("empty_msk")));
				SetTexture(TEXT("Detail_Normal_01"), GameTexture(TEXT("T_Pore_Normals2")));
				SetTexture(TEXT("PoreMask"), GameTexture(TEXT("dummy_mask")));
				SetNumber(TEXT("Detail_01_Volume"), 0.5f);
				SetNumber(TEXT("Enable_SSS_Fresnel"), 0.2f);
				SetNumber(TEXT("RoughnessMax"), 0.8f);
				SetNumber(TEXT("RoughnessMin"), 0.1f);
				SetNumber(TEXT("SSS_Flesnel_Exp"), 2.f);
				SetNumber(TEXT("Ues_Skin_Roughness"), 1.f);
				if (USubsurfaceProfile* Profile = LoadObject<USubsurfaceProfile>(nullptr, *(FString(GameTextures) + TEXT("Subsurface_Profile.Subsurface_Profile")), nullptr, LOAD_NoWarn | LOAD_Quiet))
				{
					Instance->bOverrideSubsurfaceProfile = true;
					Instance->SubsurfaceProfile = Profile;
				}
			}
			else if (Kind == EKind::Lash)
			{
				SetTexture(TEXT("BaseColor w/Alpha"), Color);
				SetNumber(TEXT("OpacityParam"), 1.f);
				SetNumber(TEXT("OpacitySwitch"), 0.f);
				SetNumber(TEXT("GreenArmy_Volume"), 0.f);
			}
			else if (bPupil)
			{
				SetTexture(TEXT("Eye_White"), Color);
				SetTexture(TEXT("Eye_Pupil_Color"), Find(EMap::PupilColor));
				SetTexture(TEXT("Eye_Pupil_Mask"), Find(EMap::PupilMask));
				SetTexture(TEXT("HighLight_CubeMap"), GameTexture(TEXT("eye_highlight_col2")));
				SetTexture(TEXT("Normal"), Normal);
				SetTexture(TEXT("ORM"), Orm);
				SetNumber(TEXT("CubeMap_Level"), 2.f);
				SetNumber(TEXT("Highlight_mask_power"), 5.f);
				SetNumber(TEXT("Pupil_Scale"), 1.f);
				SetNumber(TEXT("Roughness"), 0.5f);
				SetNumber(TEXT("EndTrance"), 2000.f);
			}
			else
			{
				SetTexture(TEXT("BaseColor"), Color);
				SetTexture(TEXT("Normal"), Normal);
				SetTexture(TEXT("ORM"), Orm);
			}
			Instance->PostEditChange();
			FAssetRegistryModule::AssetCreated(Instance);
			Package->MarkPackageDirty();
			Result.Packages.AddUnique(Package);
			Add(FString::Printf(TEXT("%s: %s, %s%s"), *Name, KindName(Kind), ParentName, Find(EMap::Color) ? *(TEXT(", ") + Find(EMap::Color)->GetName()) : TEXT("")));
			return Instance;
		}

		bool FImporter::Run(const FString& FbxFile)
		{
			FString Name = FPaths::GetBaseFilename(FbxFile);
			Name.RemoveFromStart(TEXT("SKM_"));
			Name.RemoveFromStart(TEXT("SK_"));
			Result.Name = CleanName(Name);
			Result.Folder = GetDefault<UEditPartMakerSettings>()->ImportFolder.Path / Result.Name;
			if (Result.Name.IsEmpty() || !Result.Folder.StartsWith(TEXT("/Game/")) || !FPackageName::IsValidLongPackageName(Result.Folder))
			{
				Add(TEXT("ERROR: the import folder in the settings has to be under /Game/."));
				return false;
			}
			TArray<FAssetData> Existing;
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get().GetAssetsByPath(FName(*Result.Folder), Existing, true);
			if (Existing.Num() > 0)
			{
				Add(FString::Printf(TEXT("ERROR: %s isn't empty. Delete the part first (Delete part...), or delete what is in the folder, to import it again."), *Result.Folder));
				return false;
			}

			FScopedSlowTask Progress(3.f, FText::Format(LOCTEXT("Importing", "Importing {0}..."), FText::FromString(Result.Name)));
			Progress.MakeDialog();
			Progress.EnterProgressFrame(1.f, LOCTEXT("Model", "Reading the model..."));
			USkeletalMesh* Mesh = ImportMesh(FbxFile);
			if (!Mesh)
			{
				return false;
			}
			if (!CheckFace(Mesh))
			{
				ObjectTools::ForceDeleteObjects({ Mesh }, false);
				return false;
			}
			Result.Mesh = Mesh;

			Progress.EnterProgressFrame(1.f, LOCTEXT("Materials", "Making textures and materials..."));
			FindTextures(FbxFile);
			TArray<FSkeletalMaterial> Slots = Mesh->GetMaterials();
			for (int32 Index = 0; Index < Slots.Num(); ++Index)
			{
				const FName SlotName = Slots[Index].ImportedMaterialSlotName.IsNone() ? Slots[Index].MaterialSlotName : Slots[Index].ImportedMaterialSlotName;
				const FString Key = SlotKey(SlotName.ToString());
				if (UMaterialInstanceConstant** Shared = Made.Find(Key))
				{
					Slots[Index].MaterialInterface = *Shared;
					continue;
				}
				FTextureSet* Set = FindSet(Key);
				if (!Set && Sets.Num() == 1)
				{
					Set = &Sets.CreateIterator()->Value;
				}
				if (Set)
				{
					ImportSet(Key, *Set);
				}
				const EKind Kind = FindKind(Key, Set);
				Result.bWholeBody |= Kind == EKind::Skin || Kind == EKind::Eye;
				UMaterialInstanceConstant* Material = MakeMaterial(Key, Kind, Kind == EKind::Hair && HasPaint(Mesh, Index), Set);
				Made.Add(Key, Material);
				Slots[Index].MaterialInterface = Material;
			}
			Mesh->PreEditChange(nullptr);
			Mesh->SetMaterials(Slots);
			Mesh->PostEditChange();
			Mesh->MarkPackageDirty();
			Result.Packages.AddUnique(Mesh->GetOutermost());

			SkinHairMatch::Match(Mesh, Result.Packages, Log);

			const FString ClothFile = ModelCloth::FileFor(FbxFile);
			if (!ClothFile.IsEmpty())
			{
				ModelCloth::Attach(Mesh, ClothFile, Result.Packages, Log);
			}

			TArray<FString> Unused;
			for (const TPair<FString, FTextureSet>& Pair : Sets)
			{
				if (!Pair.Value.bUsed)
				{
					Unused.Add(Pair.Key);
				}
			}
			if (Unused.Num() > 0)
			{
				Warn(TEXT("textures that fit no material slot, not imported: ") + FString::Join(Unused, TEXT(", ")));
			}

			Progress.EnterProgressFrame(1.f, LOCTEXT("Saving", "Saving..."));
			Add(FString::Printf(TEXT("%d materials and %d textures in %s"), Made.Num(), TextureCount, *Result.Folder));
			FEditorFileUtils::PromptForCheckoutAndSave(Result.Packages, false, false);
			return true;
		}
	}

	bool Import(const FString& FbxFile, FResult& Out, TArray<FString>& Log)
	{
		FImporter Importer(Out, Log);
		return Importer.Run(FbxFile);
	}

	void FillRequest(const FEditPartMakerTables& Tables, const FResult& Result, FPartRequest& Request, TArray<FString>& Log)
	{
		const UEditPartMakerSettings* Settings = GetDefault<UEditPartMakerSettings>();
		Request = FPartRequest();
		EditPartMaker::FillDefaultsFromMesh(Result.Mesh.Get(), Request);
		Request.Slot = TEXT("Suits");
		Request.FaceType = TEXT("Default");
		Request.Attire = TEXT("Any");
		Request.Gender = Result.Face == EFace::GameFemale ? TEXT("FemaleOnly") : Result.Face == EFace::GameMale ? TEXT("MaleOnly") : TEXT("Any");
		Request.WACategory = Result.bWholeBody ? Settings->WholeBodyCategory : FString(TEXT("None"));
		Request.ThumbnailPath = Settings->DefaultThumbnail.ToString();
		EditPartMaker::SuggestIds(Tables, FString(), Request.PartsID, Request.UnlockID);
		if (Tables.Parts && Tables.Parts->GetRowStruct())
		{
			if (const uint8* Existing = Tables.Parts->FindRowUnchecked(FName(*Request.RowName)))
			{
				int64 Value = 0;
				if (AEWTables::GetInt(Tables.Parts->GetRowStruct(), Existing, TEXT("PartsID"), Value)) Request.PartsID = static_cast<int32>(Value);
				if (AEWTables::GetInt(Tables.Parts->GetRowStruct(), Existing, TEXT("UnlockItemId"), Value)) Request.UnlockID = static_cast<int32>(Value);
				Request.bOverwrite = true;
				Log.Add(FString::Printf(TEXT("row %s exists already: its IDs are kept and it will be updated."), *Request.RowName));
			}
		}
		Log.Add(Result.bWholeBody
			? TEXT("a whole wrestler: made as a suit that hides the body. Wear it with HEAD (INVISIBLE).")
			: TEXT("no skin or eyes in the model: check slot and category."));
		if (Request.Gender == TEXT("Any"))
		{
			Log.Add(TEXT("check Gender: it can't be told from this model."));
		}
	}
}

#undef LOCTEXT_NAMESPACE
