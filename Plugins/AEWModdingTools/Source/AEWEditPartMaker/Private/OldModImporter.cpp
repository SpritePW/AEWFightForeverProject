#include "OldModImporter.h"
#include "EditPartMakerCore.h"
#include "EditPartMakerSettings.h"
#include "OldPack/OldPack.h"
#include "AEWDummies.h"
#include "AEWOriginals.h"
#include "AEWPackaging.h"
#include "AEWTableUtils.h"

#include "Animation/Skeleton.h"
#include "AssetRegistryModule.h"
#include "ClothConfigBase.h"
#include "ClothingAsset.h"
#include "ClothingAssetBase.h"
#include "Engine/DataTable.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Hash/CityHash.h"
#include "IMeshBuilderModule.h"
#include "ImportUtils/SkeletalMeshImportUtils.h"
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "PackageTools.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/PhysicsConstraintTemplate.h"
#include "Rendering/SkeletalMeshLODImporterData.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "Serialization/ArchiveUObject.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

#include <algorithm>

#define LOCTEXT_NAMESPACE "AEWOldModImporter"

namespace
{
	FString ToFString(const std::string& In)
	{
		return FString(UTF8_TO_TCHAR(In.c_str()));
	}

	std::string ToStd(const FString& In)
	{
		return std::string(TCHAR_TO_UTF8(*In));
	}

	FString ObjectPath(const FString& PackageName)
	{
		return PackageName + TEXT(".") + FPackageName::GetShortName(PackageName);
	}

	FString CleanAssetName(const FString& In)
	{
		FString Out;
		for (const TCHAR Char : In)
		{
			Out.AppendChar(FChar::IsAlnum(Char) || Char == TEXT('_') || Char == TEXT('-') ? Char : TEXT('_'));
		}
		return Out;
	}

	// The one in the settings, else the one that comes with the plugin.
	FString FindRetoc()
	{
		const FString Configured = GetDefault<UEditPartMakerSettings>()->RetocPath.FilePath;
		if (!Configured.IsEmpty() && FPaths::FileExists(Configured))
		{
			return FPaths::ConvertRelativePathToFull(Configured);
		}
		return AEWOriginals::BundledRetoc();
	}

	class FImporter;

	// Reads the properties of an export the way the game does, with names and links looked up in the mod.
	class FExportArchive : public FArchiveUObject
	{
	public:
		FExportArchive(FImporter& InImporter, const OldPack::FPackage& InPackage, const OldPack::FExport& InExport)
			: Importer(InImporter), Package(InPackage), Start(InExport.Offset), End(InExport.Offset + InExport.Size), Position(InExport.Offset)
		{
			SetIsLoading(true);
			SetIsPersistent(true);
			SetFilterEditorOnly(true);
		}

		virtual FString GetArchiveName() const override { return ToFString(Package.Name); }
		virtual int64 Tell() override { return static_cast<int64>(Position); }
		virtual int64 TotalSize() override { return static_cast<int64>(End); }

		virtual void Seek(int64 InPosition) override
		{
			if (InPosition < static_cast<int64>(Start) || InPosition > static_cast<int64>(End))
			{
				SetError();
				return;
			}
			Position = static_cast<size_t>(InPosition);
		}

		virtual void Serialize(void* Data, int64 Num) override
		{
			if (Num <= 0)
			{
				return;
			}
			if (IsError() || Num > static_cast<int64>(End - Position))
			{
				SetError();
				FMemory::Memzero(Data, Num);
				return;
			}
			FMemory::Memcpy(Data, Package.Data.data() + Position, Num);
			Position += static_cast<size_t>(Num);
		}

		using FArchiveUObject::operator<<;

		virtual FArchive& operator<<(FName& Value) override
		{
			uint32 Index = 0;
			uint32 Number = 0;
			*this << Index << Number;
			Index &= 0x3fffffffu;
			if (Index >= Package.Names.size())
			{
				SetError();
				Value = NAME_None;
				return *this;
			}
			Value = FName(UTF8_TO_TCHAR(Package.Names[Index].c_str()), static_cast<int32>(Number));
			return *this;
		}

		virtual FArchive& operator<<(UObject*& Value) override;

	private:
		FImporter& Importer;
		const OldPack::FPackage& Package;
		size_t Start;
		size_t End;
		size_t Position;
	};

	class FImporter
	{
	public:
		FImporter(OldModImporter::FResult& InResult, TArray<FString>& InLog) : Result(InResult), Log(InLog) {}
		~FImporter();

		bool Run(const FString& TocFile);
		UMaterial* GetHairMaterial(bool bLoad);
		UObject* Resolve(const OldPack::FPackage& Package, int32 Index, const FProperty* Property);

	private:
		bool OpenPack(const FString& TocFile);
		const OldPack::FPackage* FindMesh() const;
		UClass* FindClass(uint64 Import);
		UClass* MainClass(const OldPack::FPackage& Package);
		FString NewPackageName(const FString& OldName) const;

		template <typename T>
		T* NewAsset(const FString& PackageName);

		UObject* ImportAsset(const FString& OldName);
		UTexture2D* ImportTexture(const OldPack::FPackage& Package, const FString& NewName);
		UMaterialInterface* ImportMaterialInstance(const OldPack::FPackage& Package, const FString& NewName);
		UPhysicsAsset* ImportPhysics(const OldPack::FPackage& Package, const FString& NewName);
		USkeletalMesh* ImportMesh(const OldPack::FPackage& Package);
		void ImportCloth(const OldPack::FPackage& Package, const OldPack::FMesh& Source, const TArray<int32>& UsedSections, USkeletalMesh* Mesh);

		UObject* LoadGameAsset(const FString& PackageName, const UClass* Wanted);
		UMaterial* MakeMaterialDummy(const FString& OldName, const UMaterialInstanceConstant* Instance);
		bool BuildHairMaterial(UMaterial* Material);
		void SaveDummy(UObject* Object);
		void ReadProperties(UObject* Object, const OldPack::FPackage& Package, const OldPack::FExport& Export);
		void CreateSubobjects(const OldPack::FPackage& Package, int32 OwnerExport, UObject* Owner, TArray<UObject*>& OutObjects, TArray<int32>& OutExports);

		void Add(const FString& Line) { Log.Add(Line); }
		void Warn(const FString& Line) { Log.AddUnique(TEXT("warning: ") + Line); }

		OldModImporter::FResult& Result;
		TArray<FString>& Log;

		OldPack::FPack Pack;
		FString WorkFolder;							// what retoc unpacked, deleted afterwards
		const OldPack::FPackage* MeshPackage = nullptr;
		FString MeshFolder;

		TMap<uint64, UClass*> Classes;
		TMap<FString, UObject*> Imported;			// by lower case old package name
		TSet<FString> DoubleSided;					// new package names of materials that were two-sided in the mod
		const OldPack::FPackage* CurrentPackage = nullptr;	// whose exports are in CurrentExports
		TMap<int32, UObject*> CurrentExports;
		FString MissingParent;
		int32 Textures = 0;
		int32 Materials = 0;
		int32 Dummies = 0;
	};

	FArchive& FExportArchive::operator<<(UObject*& Value)
	{
		int32 Index = 0;
		*this << Index;
		Value = Importer.Resolve(Package, Index, GetSerializedProperty());
		return *this;
	}

	FImporter::~FImporter()
	{
		if (!WorkFolder.IsEmpty())
		{
			IFileManager::Get().DeleteDirectory(*WorkFolder, false, true);
		}
	}

	bool FImporter::OpenPack(const FString& TocFile)
	{
		const FString Retoc = FindRetoc();
		if (Retoc.IsEmpty())
		{
			Add(TEXT("ERROR: retoc.exe is missing from the plugin's ThirdParty/Retoc folder."));
			return false;
		}
		if (!FPaths::FileExists(FPaths::ChangeExtension(TocFile, TEXT("ucas"))))
		{
			Add(TEXT("ERROR: the .ucas file has to be next to the .utoc."));
			return false;
		}

		WorkFolder = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("OldMods") / FGuid::NewGuid().ToString());
		IFileManager::Get().MakeDirectory(*WorkFolder, true);
		const FString RawFolder = WorkFolder / TEXT("raw");
		const FString Parameters = FString::Printf(TEXT("unpack-raw \"%s\" \"%s\""), *FPaths::ConvertRelativePathToFull(TocFile), *RawFolder);
		int32 ReturnCode = -1;
		FString Output;
		FString Errors;
		if (!FPlatformProcess::ExecProcess(*Retoc, *Parameters, &ReturnCode, &Output, &Errors) || ReturnCode != 0)
		{
			Add(FString::Printf(TEXT("ERROR: retoc couldn't unpack the mod (code %d). %s"), ReturnCode, *(Errors + TEXT(" ") + Output).TrimStartAndEnd().Right(600)));
			return false;
		}

		const FString ChunkFolder = RawFolder / TEXT("chunks");
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(ChunkFolder / TEXT("*")), true, false);
		Files.Sort();
		std::vector<std::string> Chunks;
		for (const FString& File : Files)
		{
			Chunks.push_back(ToStd(File));
		}
		std::string Error;
		const bool bOpened = Pack.Open(Chunks,
			[ChunkFolder](const std::string& Chunk, OldPack::FBytes& Out)
			{
				TArray<uint8> Bytes;
				if (!FFileHelper::LoadFileToArray(Bytes, *(ChunkFolder / ToFString(Chunk)), FILEREAD_Silent))
				{
					return false;
				}
				Out.assign(Bytes.GetData(), Bytes.GetData() + Bytes.Num());
				return true;
			},
			[](const char* Text, uint32_t Size) { return static_cast<uint64_t>(CityHash64(Text, Size)); },
			Error);
		if (!bOpened)
		{
			Add(TEXT("ERROR: ") + ToFString(Error));
		}
		return bOpened;
	}

	UClass* FImporter::FindClass(uint64 Import)
	{
		if (Classes.Num() == 0)
		{
			for (TObjectIterator<UClass> It; It; ++It)
			{
				if (It->HasAnyClassFlags(CLASS_Native))
				{
					Classes.Add(Pack.HashPath(ToStd(It->GetPathName())), *It);
				}
			}
		}
		return OldPack::FPack::IsScriptImport(Import) ? Classes.FindRef(OldPack::FPack::ImportHash(Import)) : nullptr;
	}

	UClass* FImporter::MainClass(const OldPack::FPackage& Package)
	{
		const int32 Main = Package.MainExport();
		return Main >= 0 ? FindClass(Package.Exports[Main].Class) : nullptr;
	}

	const OldPack::FPackage* FImporter::FindMesh() const
	{
		FImporter* Self = const_cast<FImporter*>(this);
		const OldPack::FPackage* Best = nullptr;
		for (const OldPack::FPackage& Package : Pack.GetPackages())
		{
			const UClass* Class = Self->MainClass(Package);
			if (Class && Class->IsChildOf(USkeletalMesh::StaticClass()) && (!Best || Package.Data.size() > Best->Data.size()))
			{
				if (Best)
				{
					Self->Warn(FString::Printf(TEXT("the mod has more than one model; only %s is imported."), *ToFString(Package.AssetName())));
				}
				Best = &Package;
			}
		}
		return Best;
	}

	FString FImporter::NewPackageName(const FString& OldName) const
	{
		if (OldName.StartsWith(MeshFolder + TEXT("/"), ESearchCase::IgnoreCase))
		{
			return Result.Folder + OldName.Mid(MeshFolder.Len());
		}
		return Result.Folder / TEXT("Shared") / FPackageName::GetShortName(OldName);
	}

	template <typename T>
	T* FImporter::NewAsset(const FString& PackageName)
	{
		UPackage* Package = CreatePackage(*PackageName);
		Package->FullyLoad();
		T* Object = NewObject<T>(Package, T::StaticClass(), FName(*FPackageName::GetShortName(PackageName)), RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Object);
		Package->MarkPackageDirty();
		Result.Packages.Add(Package);
		return Object;
	}

	void FImporter::ReadProperties(UObject* Object, const OldPack::FPackage& Package, const OldPack::FExport& Export)
	{
		FExportArchive Ar(*this, Package, Export);
		Object->GetClass()->SerializeTaggedProperties(Ar, reinterpret_cast<uint8*>(Object), Object->GetClass(), nullptr);
		if (Ar.IsError())
		{
			Warn(FString::Printf(TEXT("some settings of %s couldn't be read."), *Object->GetName()));
		}
	}

	void FImporter::SaveDummy(UObject* Object)
	{
		UPackage* Package = Object->GetOutermost();
		FAssetRegistryModule::AssetCreated(Object);
		Package->MarkPackageDirty();
		const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
		if (UPackage::SavePackage(Package, Object, RF_Public | RF_Standalone, *File, GError, nullptr, false, true, SAVE_NoError))
		{
			AEWDummies::Register(Package->GetName());
			++Dummies;
		}
		else
		{
			Warn(TEXT("couldn't save the stand-in for ") + Package->GetName());
		}
	}

	UObject* FImporter::LoadGameAsset(const FString& InPackageName, const UClass* Wanted)
	{
		FString PackageName = InPackageName;
		for (const TPair<FString, FString>& Swap : GetDefault<UEditPartMakerSettings>()->MaterialSwaps)
		{
			if (Swap.Key.Equals(PackageName, ESearchCase::IgnoreCase))
			{
				PackageName = Swap.Value;
			}
		}
		UObject* Object = nullptr;
		if (FPackageName::DoesPackageExist(PackageName))
		{
			Object = StaticLoadObject(UObject::StaticClass(), nullptr, *ObjectPath(PackageName), nullptr, LOAD_NoWarn | LOAD_Quiet);
		}
		if (!Object && Wanted && Wanted->IsChildOf(UTexture::StaticClass()))
		{
			// The game finds its own texture at this path; the project only needs something to link to.
			UTexture2D* Texture = NewObject<UTexture2D>(CreatePackage(*PackageName), FName(*FPackageName::GetShortName(PackageName)), RF_Public | RF_Standalone);
			TArray<uint8> Pixels;
			Pixels.Init(128, 4 * 4 * 4);
			Texture->Source.Init(4, 4, 1, 1, TSF_BGRA8, Pixels.GetData());
			Texture->PostEditChange();
			SaveDummy(Texture);
			Object = Texture;
		}
		else if (!Object && Wanted && Wanted->IsChildOf(UMaterialInterface::StaticClass()))
		{
			MissingParent = PackageName;
		}
		if (Object && Wanted && !Object->IsA(Wanted))
		{
			Warn(FString::Printf(TEXT("%s is a %s in this project, not a %s."), *PackageName, *Object->GetClass()->GetName(), *Wanted->GetName()));
			return nullptr;
		}
		return Object;
	}

	UObject* FImporter::Resolve(const OldPack::FPackage& Package, int32 Index, const FProperty* Property)
	{
		if (Index == 0)
		{
			return nullptr;
		}
		if (Index > 0)
		{
			return CurrentPackage == &Package ? CurrentExports.FindRef(Index - 1) : nullptr;
		}
		const size_t ImportIndex = static_cast<size_t>(-(Index + 1));
		if (ImportIndex >= Package.Imports.size())
		{
			return nullptr;
		}
		const uint64 Import = Package.Imports[ImportIndex];
		if (OldPack::FPack::IsScriptImport(Import))
		{
			return FindClass(Import);
		}
		const FString Name = ToFString(Pack.ResolveImport(Package, Import));
		if (Name.IsEmpty())
		{
			return nullptr;
		}

		const UClass* Wanted = nullptr;
		if (const FArrayProperty* Array = CastField<FArrayProperty>(Property))
		{
			Property = Array->Inner;
		}
		if (const FObjectPropertyBase* Link = CastField<FObjectPropertyBase>(Property))
		{
			Wanted = Link->PropertyClass;
		}

		const OldPack::FPackage* InPack = Pack.FindPackage(ToStd(Name));
		const UClass* InPackClass = InPack ? MainClass(*InPack) : nullptr;
		if (InPackClass && (InPackClass->IsChildOf(UTexture2D::StaticClass()) || InPackClass->IsChildOf(UMaterialInstanceConstant::StaticClass()) || InPackClass->IsChildOf(UPhysicsAsset::StaticClass())))
		{
			return ImportAsset(Name);
		}
		if (InPackClass && InPackClass->IsChildOf(UMaterial::StaticClass()))
		{
			if (UObject** Own = Imported.Find(Name.ToLower()))
			{
				return *Own;
			}
			// The MM_Hair_2 that all old wrestler mods have, by the hash of its file.
			if (CityHash64(reinterpret_cast<const char*>(InPack->Data.data()), static_cast<uint32>(InPack->Data.size())) == 0x095852039c4d1af9ull)
			{
				if (UMaterial* Hair = GetHairMaterial(true))
				{
					Imported.Add(Name.ToLower(), Hair);
					return Hair;
				}
			}
			// Another material the mod brought along itself: it gets its own copy.
			if (!Property)
			{
				return MakeMaterialDummy(Name, GetDefault<UMaterialInstanceConstant>());
			}
			MissingParent = Name;
			return nullptr;
		}
		return LoadGameAsset(Name, Wanted);
	}

	UObject* FImporter::ImportAsset(const FString& OldName)
	{
		const FString Key = OldName.ToLower();
		if (UObject** Found = Imported.Find(Key))
		{
			return *Found;
		}
		const OldPack::FPackage* Package = Pack.FindPackage(ToStd(OldName));
		const UClass* Class = Package ? MainClass(*Package) : nullptr;
		if (!Class)
		{
			return nullptr;
		}
		// The links of the package that asked for this one are kept.
		TGuardValue<const OldPack::FPackage*> PackageGuard(CurrentPackage, nullptr);
		TGuardValue<TMap<int32, UObject*>> ExportGuard(CurrentExports, TMap<int32, UObject*>());
		TGuardValue<FString> ParentGuard(MissingParent, FString());

		FString NewName = NewPackageName(ToFString(Package->Name));
		for (int32 Number = 2; FindPackage(nullptr, *NewName) && Result.Packages.Contains(FindPackage(nullptr, *NewName)); ++Number)
		{
			NewName = FString::Printf(TEXT("%s_%d"), *NewPackageName(ToFString(Package->Name)), Number);
		}
		UObject* Object = nullptr;
		if (Class->IsChildOf(UTexture2D::StaticClass()))
		{
			Object = ImportTexture(*Package, NewName);
		}
		else if (Class->IsChildOf(UMaterialInstanceConstant::StaticClass()))
		{
			Object = ImportMaterialInstance(*Package, NewName);
		}
		else if (Class->IsChildOf(UPhysicsAsset::StaticClass()))
		{
			Object = ImportPhysics(*Package, NewName);
		}
		Imported.Add(Key, Object);
		return Object;
	}

	UTexture2D* FImporter::ImportTexture(const OldPack::FPackage& Package, const FString& NewName)
	{
		OldPack::FImage Image;
		std::string Error;
		if (!Pack.ReadImage(Package, Image, Error))
		{
			Warn(FString::Printf(TEXT("%s: %s"), *ToFString(Package.AssetName()), *ToFString(Error)));
			return nullptr;
		}
		const bool bNoAlpha = Image.Format == "PF_DXT1";
		if (bNoAlpha)
		{
			for (size_t Pixel = 3; Pixel < Image.BGRA.size(); Pixel += 4)
			{
				Image.BGRA[Pixel] = 255;
			}
		}
		UTexture2D* Texture = NewAsset<UTexture2D>(NewName);
		Texture->PreEditChange(nullptr);
		ReadProperties(Texture, Package, Package.Exports[Package.MainExport()]);
		Texture->Source.Init(Image.Width, Image.Height, 1, 1, TSF_BGRA8, Image.BGRA.data());
		Texture->CompressionNoAlpha = bNoAlpha;
		Texture->SetLightingGuid();
		Texture->PostEditChange();
		++Textures;
		return Texture;
	}

	// MM_Hair_2 of the old mods, read from its compiled shaders: base color is the vertex color, the textures give the rest.
	bool FImporter::BuildHairMaterial(UMaterial* Material)
	{
		UMaterialFunctionInterface* Dither = LoadObject<UMaterialFunctionInterface>(nullptr, TEXT("/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA.DitherTemporalAA"));
		if (!Dither)
		{
			return false;
		}

		const auto Place = [Material](UMaterialExpression* Expression, int32 X, int32 Y)
		{
			Expression->Material = Material;
			Expression->MaterialExpressionEditorX = X;
			Expression->MaterialExpressionEditorY = Y;
			Expression->UpdateMaterialExpressionGuid(true, false);
			Expression->UpdateParameterGuid(true, false);
			Material->Expressions.Add(Expression);
		};
		const auto Texture = [this, Material, &Place](const TCHAR* Name, const TCHAR* Asset, int32 Y)
		{
			UMaterialExpressionTextureSampleParameter2D* Sample = NewObject<UMaterialExpressionTextureSampleParameter2D>(Material);
			Sample->ParameterName = Name;
			Sample->Texture = Cast<UTexture>(LoadGameAsset(FString(TEXT("/Game/GameData/Resources/Models/WrestlerData/_Common/Texture/")) + Asset, UTexture2D::StaticClass()));
			Sample->AutoSetSampleType();
			Place(Sample, -1000, Y);
			return Sample;
		};
		const auto Scalar = [Material, &Place](const TCHAR* Name, float Value, int32 Y)
		{
			UMaterialExpressionScalarParameter* Parameter = NewObject<UMaterialExpressionScalarParameter>(Material);
			Parameter->ParameterName = Name;
			Parameter->DefaultValue = Value;
			Place(Parameter, -650, Y);
			return Parameter;
		};
		const auto Multiply = [Material, &Place](UMaterialExpression* A, int32 Output, UMaterialExpression* B, int32 Y)
		{
			UMaterialExpressionMultiply* Product = NewObject<UMaterialExpressionMultiply>(Material);
			Product->A.Connect(Output, A);
			Product->B.Connect(0, B);
			Place(Product, -400, Y);
			return Product;
		};

		// Outputs of a texture: 0 = RGB, 1 = R, 2 = G, 3 = B, 4 = A
		UMaterialExpressionTextureSampleParameter2D* Color = Texture(TEXT("BaseColor w/Alpha"), TEXT("common_checker_col"), 900);
		UMaterialExpressionTextureSampleParameter2D* Packed = Texture(TEXT("aO/Roughness/Metallic/Specular"), TEXT("common_checker_orm"), 100);
		UMaterialExpressionTextureSampleParameter2D* Normal = Texture(TEXT("Normal"), TEXT("common_checker_nml"), 1200);
		UMaterialExpressionTextureSampleParameter2D* Direction = Texture(TEXT("AnisotropyMap"), TEXT("dummy_80p_gray"), 500);
		if (Normal->SamplerType != SAMPLERTYPE_Normal)
		{
			Normal->Texture = LoadObject<UTexture2D>(nullptr, TEXT("/Engine/EngineMaterials/DefaultNormal.DefaultNormal"));
			Normal->AutoSetSampleType();
		}

		UMaterialExpressionVertexColor* VertexColor = NewObject<UMaterialExpressionVertexColor>(Material);
		Place(VertexColor, -400, -200);
		UMaterialExpressionVectorParameter* Green = NewObject<UMaterialExpressionVectorParameter>(Material);
		Green->ParameterName = TEXT("GreenColor");
		Green->DefaultValue = FLinearColor(0.f, 0.625f, 0.f, 1.f);
		Place(Green, -1000, 700);

		UMaterialExpressionMaterialFunctionCall* Mask = NewObject<UMaterialExpressionMaterialFunctionCall>(Material);
		Place(Mask, -200, 900);
		Mask->SetMaterialFunction(Dither);
		FFunctionExpressionInput* Threshold = Mask->FunctionInputs.FindByPredicate([](const FFunctionExpressionInput& Input)
		{
			return Input.Input.InputName == TEXT("Alpha Threshold");
		});
		if (!Threshold)
		{
			Material->Expressions.Empty();
			return false;
		}
		Threshold->Input.Connect(0, Multiply(Color, 4, Scalar(TEXT("OpacityParam"), 1.f, 1000), 900));

		Material->BlendMode = BLEND_Masked;
		Material->TwoSided = true;
		Material->BaseColor.Connect(0, VertexColor);
		Material->Metallic.Connect(0, Multiply(Packed, 3, Scalar(TEXT("Metallic"), 0.f, 0), 0));
		Material->Specular.Connect(4, Packed);
		Material->Roughness.Connect(0, Multiply(Packed, 2, Scalar(TEXT("Roughness"), 0.5f, 200), 200));
		Material->AmbientOcclusion.Connect(1, Packed);
		Material->Anisotropy.Connect(0, Multiply(Direction, 1, Scalar(TEXT("AnisotropyScale"), 1.f, 500), 500));
		Material->Normal.Connect(0, Normal);
		Material->EmissiveColor.Connect(0, Multiply(Green, 0, Scalar(TEXT("GreenArmy_Volume"), 0.f, 700), 700));
		Material->OpacityMask.Connect(0, Mask);
		return true;
	}

	// One MM_Hair_2 for all imported mods, where the old mods had it. It is packaged in Essentials_P.
	UMaterial* FImporter::GetHairMaterial(bool bLoad)
	{
		const FString Folder = TEXT("/Game/GameData/Resources/Models/WrestlerData/_Common/Material");
		const FString PackageName = Folder / TEXT("MM_Hair_2");
		const FString LabelName = Folder / TEXT("PAL_MasterMaterials");
		const bool bLabelled = FPackageName::DoesPackageExist(LabelName) && AEWPackaging::IsEssentialLabel(LabelName);
		if (!bLoad && bLabelled && FPackageName::DoesPackageExist(PackageName))
		{
			return nullptr;
		}
		UMaterial* Material = FPackageName::DoesPackageExist(PackageName) ? LoadObject<UMaterial>(nullptr, *ObjectPath(PackageName)) : nullptr;
		TArray<UPackage*> ToSave;
		if (!Material)
		{
			Material = NewObject<UMaterial>(CreatePackage(*PackageName), TEXT("MM_Hair_2"), RF_Public | RF_Standalone);
			Material->bUsedWithSkeletalMesh = true;
			Material->bUsedWithClothing = true;
			if (!BuildHairMaterial(Material))
			{
				Material->ClearFlags(RF_Public | RF_Standalone);
				Material->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
				return nullptr;
			}
			Material->PostEditChange();
			FAssetRegistryModule::AssetCreated(Material);
			Material->MarkPackageDirty();
			ToSave.Add(Material->GetOutermost());
			Add(FString::Printf(TEXT("made %s, the hair material of all old wrestler mods."), *PackageName));
		}
		if (!bLabelled)
		{
			AEWPackaging::AddToEssentials(LabelName, { Material }, ToSave, &Log);
		}
		if (ToSave.Num() > 0)
		{
			UEditorLoadingAndSavingUtils::SavePackages(ToSave, false);
		}
		return Material;
	}

	// Own materials of the mod go into its folder and keep the original inside. Others are the game's: at their own path and never packaged.
	UMaterial* FImporter::MakeMaterialDummy(const FString& OldName, const UMaterialInstanceConstant* Instance)
	{
		const OldPack::FPackage* Own = Pack.FindPackage(ToStd(OldName));
		FString PackageName = Own ? NewPackageName(ToFString(Own->Name)) : OldName;
		for (int32 Number = 2; Own && FindPackage(nullptr, *PackageName); ++Number)
		{
			// The original can only get another folder, not another name.
			PackageName = Result.Folder / FString::Printf(TEXT("Shared%d"), Number) / FPackageName::GetShortName(OldName);
		}
		const FString Name = FPackageName::GetShortName(PackageName);
		UMaterial* Material = NewObject<UMaterial>(CreatePackage(*PackageName), FName(*Name), RF_Public | RF_Standalone);
		Material->bUsedWithSkeletalMesh = true;
		Material->bUsedWithClothing = true;
		if (Name.Contains(TEXT("Translucent")))
		{
			Material->BlendMode = BLEND_Translucent;
			Material->TwoSided = true;
		}
		else if (Name.Contains(TEXT("CutOut")) || Name.Contains(TEXT("Hair")))
		{
			Material->BlendMode = BLEND_Masked;
			Material->TwoSided = true;
		}

		int32 Row = 0;
		auto Place = [Material, &Row](UMaterialExpression* Expression)
		{
			Expression->MaterialExpressionEditorX = -400;
			Expression->MaterialExpressionEditorY = 250 * Row++;
			Material->Expressions.Add(Expression);
		};
		for (const FTextureParameterValue& Value : Instance->TextureParameterValues)
		{
			if (!Value.ParameterValue)
			{
				continue;
			}
			UMaterialExpressionTextureSampleParameter2D* Sample = NewObject<UMaterialExpressionTextureSampleParameter2D>(Material);
			Sample->ParameterName = Value.ParameterInfo.Name;
			Sample->Texture = Value.ParameterValue;
			Sample->AutoSetSampleType();
			Place(Sample);
			const FString Parameter = Value.ParameterInfo.Name.ToString();
			if (Parameter.StartsWith(TEXT("BaseColor")) || Parameter.StartsWith(TEXT("Base_color")) || Parameter == TEXT("Eye_White"))
			{
				Material->BaseColor.Connect(0, Sample);
				Material->Opacity.Connect(4, Sample);
				Material->OpacityMask.Connect(4, Sample);
			}
			else if (Parameter == TEXT("Normal"))
			{
				Material->Normal.Connect(0, Sample);
			}
		}
		for (const FScalarParameterValue& Value : Instance->ScalarParameterValues)
		{
			UMaterialExpressionScalarParameter* Scalar = NewObject<UMaterialExpressionScalarParameter>(Material);
			Scalar->ParameterName = Value.ParameterInfo.Name;
			Scalar->DefaultValue = Value.ParameterValue;
			Place(Scalar);
		}
		for (const FVectorParameterValue& Value : Instance->VectorParameterValues)
		{
			UMaterialExpressionVectorParameter* Vector = NewObject<UMaterialExpressionVectorParameter>(Material);
			Vector->ParameterName = Value.ParameterInfo.Name;
			Vector->DefaultValue = Value.ParameterValue;
			Place(Vector);
		}
		Material->PostEditChange();
		if (Own)
		{
			AEWOriginals::Store(Material, ToFString(Own->Name), WorkFolder / TEXT("raw/chunks"), ToFString(Own->Chunk), Log);
			FAssetRegistryModule::AssetCreated(Material);
			Material->MarkPackageDirty();
			Result.Packages.Add(Material->GetOutermost());
			Imported.Add(OldName.ToLower(), Material);
			++Materials;
			return Material;
		}
		SaveDummy(Material);
		return Material;
	}

	UMaterialInterface* FImporter::ImportMaterialInstance(const OldPack::FPackage& Package, const FString& NewName)
	{
		UMaterialInstanceConstant* Instance = NewAsset<UMaterialInstanceConstant>(NewName);
		MissingParent.Empty();
		ReadProperties(Instance, Package, Package.Exports[Package.MainExport()]);

		// Overrides need shaders of their own, which can't be made from the game's materials. Two-sided is done with the model instead.
		const FMaterialInstanceBasePropertyOverrides Overrides = Instance->BasePropertyOverrides;
		Instance->BasePropertyOverrides = FMaterialInstanceBasePropertyOverrides();
		Instance->bHasStaticPermutationResource = false;

		UMaterialInterface* Parent = Instance->Parent;
		if (!Parent && !MissingParent.IsEmpty())
		{
			Parent = MakeMaterialDummy(MissingParent, Instance);
		}
		Instance->Parent = nullptr;
		if (Parent)
		{
			Instance->SetParentEditorOnly(Parent, false);
		}
		else
		{
			Warn(FString::Printf(TEXT("%s has no parent material."), *Instance->GetName()));
		}

		if (Overrides.bOverride_TwoSided && Overrides.TwoSided && Parent && !Parent->IsTwoSided())
		{
			DoubleSided.Add(NewName);
		}
		if (Overrides.bOverride_BlendMode || Overrides.bOverride_ShadingModel || Overrides.bOverride_OpacityMaskClipValue || Overrides.bOverride_DitheredLODTransition)
		{
			Warn(FString::Printf(TEXT("%s changed the blend mode, shading or mask of its parent; that was left out, so check how it looks."), *Instance->GetName()));
		}
		Instance->PostEditChange();
		++Materials;
		return Instance;
	}

	void FImporter::CreateSubobjects(const OldPack::FPackage& Package, int32 OwnerExport, UObject* Owner, TArray<UObject*>& OutObjects, TArray<int32>& OutExports)
	{
		for (size_t Index = 0; Index < Package.Exports.size(); ++Index)
		{
			const OldPack::FExport& Export = Package.Exports[Index];
			if (Export.OuterExport() != OwnerExport)
			{
				continue;
			}
			UClass* Class = FindClass(Export.Class);
			if (!Class || Class->HasAnyClassFlags(CLASS_Abstract))
			{
				Warn(FString::Printf(TEXT("%s: unknown kind of object, left out."), *ToFString(Export.Name)));
				continue;
			}
			const FName Name(UTF8_TO_TCHAR(Export.Name.c_str()));
			UObject* Object = StaticFindObjectFast(nullptr, Owner, Name);
			if (!Object || !Object->IsA(Class))
			{
				Object = NewObject<UObject>(Owner, Class, Object ? NAME_None : Name, RF_Transactional);
			}
			CurrentExports.Add(static_cast<int32>(Index), Object);
			OutObjects.Add(Object);
			OutExports.Add(static_cast<int32>(Index));
		}
	}

	UPhysicsAsset* FImporter::ImportPhysics(const OldPack::FPackage& Package, const FString& NewName)
	{
		const int32 Main = Package.MainExport();
		UPhysicsAsset* Asset = NewAsset<UPhysicsAsset>(NewName);
		CurrentPackage = &Package;
		CurrentExports.Reset();
		CurrentExports.Add(Main, Asset);
		TArray<UObject*> Objects;
		TArray<int32> Exports;
		CreateSubobjects(Package, Main, Asset, Objects, Exports);
		for (int32 Index = 0; Index < Objects.Num(); ++Index)
		{
			ReadProperties(Objects[Index], Package, Package.Exports[Exports[Index]]);
		}
		const OldPack::FExport& MainExport = Package.Exports[Main];
		ReadProperties(Asset, Package, MainExport);

		// After the properties: which pairs of bodies ignore each other.
		const size_t Tail = Package.SkipProperties(MainExport.Offset, MainExport.Offset + MainExport.Size);
		if (Tail != 0)
		{
			FExportArchive Ar(*this, Package, MainExport);
			Ar.Seek(static_cast<int64>(Tail));
			uint32 HasGuid = 0;
			Ar << HasGuid;
			if (HasGuid != 0)
			{
				FGuid Guid;
				Ar << Guid;
			}
			Ar << Asset->CollisionDisableTable;
			if (Ar.IsError())
			{
				Asset->CollisionDisableTable.Reset();
			}
		}

		Asset->SkeletalBodySetups.RemoveAll([](const USkeletalBodySetup* Body) { return Body == nullptr; });
		Asset->ConstraintSetup.RemoveAll([](const UPhysicsConstraintTemplate* Constraint) { return Constraint == nullptr; });
		for (USkeletalBodySetup* Body : Asset->SkeletalBodySetups)
		{
			Body->InvalidatePhysicsData();
			Body->CreatePhysicsMeshes();
		}
		Asset->UpdateBodySetupIndexMap();
		Asset->UpdateBoundsBodiesArray();
		return Asset;
	}

	USkeletalMesh* FImporter::ImportMesh(const OldPack::FPackage& Package)
	{
		OldPack::FMesh Source;
		std::string Error;
		if (!Pack.ReadMesh(Package, Source, Error))
		{
			Add(TEXT("ERROR: ") + ToFString(Error));
			return nullptr;
		}
		const OldPack::FExport& Export = Package.Exports[Package.MainExport()];
		auto ReadLink = [this, &Package, &Export](const char* Property, const UClass* Wanted) -> UObject*
		{
			OldPack::FCursor Value;
			UObject* Object = Package.FindProperty(Export, Property, Value) ? Resolve(Package, Value.Get<int32_t>(), nullptr) : nullptr;
			return Object && Object->IsA(Wanted) ? Object : nullptr;
		};
		USkeleton* Skeleton = Cast<USkeleton>(ReadLink("Skeleton", USkeleton::StaticClass()));
		if (!Skeleton)
		{
			Add(TEXT("ERROR: the model's skeleton isn't in this project."));
			return nullptr;
		}

		FSkeletalMeshImportData Data;
		TArray<int32> UsedSections;
		TSet<FString> SlotNames;
		int32 DoubledTriangles = 0;
		int32 LeftOut = 0;

		TArray<int32> Children;
		Children.SetNumZeroed(static_cast<int32>(Source.Bones.size()));
		for (const OldPack::FBone& Bone : Source.Bones)
		{
			if (Bone.Parent >= 0)
			{
				++Children[Bone.Parent];
			}
		}
		for (size_t Index = 0; Index < Source.Bones.size(); ++Index)
		{
			const OldPack::FBone& Bone = Source.Bones[Index];
			SkeletalMeshImportData::FBone& Target = Data.RefBonesBinary.AddZeroed_GetRef();
			Target.Name = ToFString(Bone.Name);
			Target.ParentIndex = Bone.Parent;
			Target.NumChildren = Children[static_cast<int32>(Index)];
			Target.BonePos.Transform = FTransform(FQuat(Bone.Rotation[0], Bone.Rotation[1], Bone.Rotation[2], Bone.Rotation[3]),
				FVector(Bone.Translation[0], Bone.Translation[1], Bone.Translation[2]), FVector(Bone.Scale[0], Bone.Scale[1], Bone.Scale[2]));
		}

		auto AddVertex = [&Data, &Source](uint32 Vertex)
		{
			const OldPack::FVertex& From = Source.Vertices[Vertex];
			const int32 Point = Data.Points.Add(FVector(From.Position[0], From.Position[1], From.Position[2]));
			Data.PointToRawMap.Add(Point);
			for (const OldPack::FInfluence& Influence : Source.Influences[Vertex])
			{
				SkeletalMeshImportData::FRawBoneInfluence& Target = Data.Influences.AddZeroed_GetRef();
				Target.VertexIndex = Point;
				Target.BoneIndex = Influence.Bone;
				Target.Weight = Influence.Weight;
			}
			return Point;
		};

		for (size_t SectionIndex = 0; SectionIndex < Source.Sections.size(); ++SectionIndex)
		{
			const OldPack::FSection& Section = Source.Sections[SectionIndex];
			const OldPack::FMeshMaterial& Slot = Source.Materials[Section.Material];

			// Low-poly shapes with an invisible material are what the cloth was made from; nobody sees them.
			if (Slot.Object < 0 && static_cast<size_t>(-(Slot.Object + 1)) < Package.Imports.size())
			{
				const OldPack::FPackage* SlotPackage = Pack.FindPackage(Pack.ResolveImport(Package, Package.Imports[static_cast<size_t>(-(Slot.Object + 1))]));
				const UClass* SlotClass = SlotPackage ? MainClass(*SlotPackage) : nullptr;
				if (SlotClass && SlotClass->IsChildOf(UMaterial::StaticClass()))
				{
					const std::vector<std::string>& Names = SlotPackage->Names;
					const bool bTranslucent = std::find(Names.begin(), Names.end(), "BLEND_Translucent") != Names.end();
					const bool bTextures = std::find(Names.begin(), Names.end(), "ReferencedTextures") != Names.end();
					if (bTranslucent && !bTextures && !Section.bHasCloth)
					{
						++LeftOut;
						continue;
					}
					Warn(FString::Printf(TEXT("%s is a material of the mod itself, which can't be restored. Set a material for that slot."), *ToFString(SlotPackage->AssetName())));
				}
			}
			if (Section.Triangles == 0 || Section.bDisabled)
			{
				continue;
			}
			UMaterialInterface* Material = Cast<UMaterialInterface>(Resolve(Package, Slot.Object, nullptr));

			// Every section gets a slot of its own, so that sections stay apart and cloth finds its section again.
			FString SlotName = ToFString(Slot.Slot);
			for (int32 Number = 2; SlotNames.Contains(SlotName); ++Number)
			{
				SlotName = FString::Printf(TEXT("%s_%d"), *ToFString(Slot.Slot), Number);
			}
			SlotNames.Add(SlotName);
			const int32 MaterialIndex = Data.Materials.AddDefaulted();
			Data.Materials[MaterialIndex].Material = Material;
			Data.Materials[MaterialIndex].MaterialImportName = SlotName;
			UsedSections.Add(static_cast<int32>(SectionIndex));

			const int32 Sides = Material && DoubleSided.Contains(Material->GetOutermost()->GetName()) ? 2 : 1;
			for (int32 Side = 0; Side < Sides; ++Side)
			{
				const int32 FirstPoint = Data.Points.Num();
				for (uint32 Vertex = 0; Vertex < Section.Vertices; ++Vertex)
				{
					AddVertex(Section.FirstVertex + Vertex);
				}
				const float Flip = Side == 0 ? 1.f : -1.f;
				for (uint32 Triangle = 0; Triangle < Section.Triangles; ++Triangle)
				{
					uint32 Corners[3];
					bool bInside = true;
					for (int32 Corner = 0; Corner < 3; ++Corner)
					{
						Corners[Corner] = Source.Indices[Section.FirstIndex + Triangle * 3 + (Side == 0 ? Corner : 2 - Corner)];
						bInside &= Corners[Corner] >= Section.FirstVertex && Corners[Corner] < Section.FirstVertex + Section.Vertices;
					}
					if (!bInside)
					{
						continue;
					}
					SkeletalMeshImportData::FTriangle& Face = Data.Faces.AddZeroed_GetRef();
					Face.MatIndex = static_cast<uint16>(MaterialIndex);
					Face.SmoothingGroups = 1;
					const OldPack::FVertex* Vertices[3] = { &Source.Vertices[Corners[0]], &Source.Vertices[Corners[1]], &Source.Vertices[Corners[2]] };
					FVector Points[3];
					for (int32 Corner = 0; Corner < 3; ++Corner)
					{
						Points[Corner] = FVector(Vertices[Corner]->Position[0], Vertices[Corner]->Position[1], Vertices[Corner]->Position[2]);
					}
					const FVector FaceNormal = ((Points[2] - Points[0]) ^ (Points[1] - Points[0])).GetSafeNormal();
					for (int32 Corner = 0; Corner < 3; ++Corner)
					{
						const OldPack::FVertex& From = *Vertices[Corner];
						SkeletalMeshImportData::FVertex Wedge;
						Wedge.VertexIndex = static_cast<uint32>(FirstPoint) + Corners[Corner] - Section.FirstVertex;
						Wedge.MatIndex = static_cast<uint8>(MaterialIndex);
						Wedge.Color = FColor(From.Color[2], From.Color[1], From.Color[0], From.Color[3]);
						for (uint32 Channel = 0; Channel < Source.TexCoords && Channel < MAX_TEXCOORDS; ++Channel)
						{
							Wedge.UVs[Channel] = FVector2D(From.UVs[Channel][0], From.UVs[Channel][1]);
						}
						Face.WedgeIndex[Corner] = static_cast<uint32>(Data.Wedges.Add(Wedge));

						FVector Normal = FVector(From.TangentZ[0], From.TangentZ[1], From.TangentZ[2]) * Flip;
						if (!Normal.Normalize(0.01f))
						{
							Normal = FaceNormal;
						}
						FVector TangentX(From.TangentX[0], From.TangentX[1], From.TangentX[2]);
						TangentX = (TangentX - Normal * (TangentX | Normal)).GetSafeNormal(0.01f);
						FVector TangentY(From.TangentY[0], From.TangentY[1], From.TangentY[2]);
						if (TangentX.IsZero())
						{
							Normal.FindBestAxisVectors(TangentX, TangentY);
						}
						const float Handedness = ((Normal ^ TangentX) | TangentY) < 0.f ? -1.f : 1.f;
						Face.TangentX[Corner] = TangentX;
						Face.TangentY[Corner] = (Normal ^ TangentX) * Handedness;
						Face.TangentZ[Corner] = Normal;
					}
					DoubledTriangles += Side;
				}
			}
		}
		if (Data.Faces.Num() == 0)
		{
			Add(TEXT("ERROR: the model has nothing to show."));
			return nullptr;
		}
		Data.NumTexCoords = FMath::Min<uint32>(Source.TexCoords, MAX_TEXCOORDS);
		Data.MaxMaterialIndex = static_cast<uint32>(Data.Materials.Num() - 1);
		Data.bHasVertexColors = Source.bVertexColors;
		Data.bHasNormals = true;
		Data.bHasTangents = true;

		USkeletalMesh* Mesh = NewAsset<USkeletalMesh>(Result.Folder / (TEXT("SK_") + Result.Name));
		int32 Depth = 0;
		{
			FScopedSkeletalMeshPostEditChange PostEditChange(Mesh);
			Mesh->PreEditChange(nullptr);
			Mesh->InvalidateDeriveDataCacheGUID();
			FSkeletalMeshModel* Model = Mesh->GetImportedModel();
			Model->LODModels.Empty();
			Model->LODModels.Add(new FSkeletalMeshLODModel());

			SkeletalMeshImportUtils::ProcessImportMeshMaterials(Mesh->GetMaterials(), Data);
			for (int32 Index = 0; Index < Data.Materials.Num(); ++Index)
			{
				FSkeletalMaterial& Material = Mesh->GetMaterials()[Index];
				Material.MaterialSlotName = FName(*Data.Materials[Index].MaterialImportName);
				Material.ImportedMaterialSlotName = Material.MaterialSlotName;
				Material.MaterialInterface = Data.Materials[Index].Material.Get();
			}
			if (!SkeletalMeshImportUtils::ProcessImportMeshSkeleton(Skeleton, Mesh->GetRefSkeleton(), Depth, Data))
			{
				Add(TEXT("ERROR: the model's bones can't be used."));
				return nullptr;
			}
			SkeletalMeshImportUtils::ProcessImportMeshInfluences(Data, Mesh->GetPathName());
			Mesh->SaveLODImportedData(0, Data);
			Mesh->SetLODImportedDataVersions(0, ESkeletalMeshGeoImportVersions::LatestVersion, ESkeletalMeshSkinningImportVersions::LatestVersion);

			Mesh->ResetLODInfo();
			FSkeletalMeshLODInfo& Info = Mesh->AddLODInfo();
			Info.ReductionSettings.NumOfTrianglesPercentage = 1.f;
			Info.ReductionSettings.NumOfVertPercentage = 1.f;
			Info.ReductionSettings.MaxDeviationPercentage = 0.f;
			Info.LODHysteresis = 0.02f;
			Info.BuildSettings.bRecomputeNormals = false;
			Info.BuildSettings.bRecomputeTangents = false;
			Info.BuildSettings.bUseMikkTSpace = false;
			Info.BuildSettings.bRemoveDegenerates = false;

			Mesh->SetImportedBounds(FBoxSphereBounds(FBox(Data.Points)));
			Mesh->SetHasVertexColors(Data.bHasVertexColors);
			Mesh->SetVertexColorGuid(Data.bHasVertexColors ? FGuid::NewGuid() : FGuid());
			Model->LODModels[0].NumTexCoords = FMath::Max<uint32>(1, Data.NumTexCoords);

			const ITargetPlatform* Platform = GetTargetPlatformManagerRef().GetRunningTargetPlatform();
			const FSkeletalMeshBuildParameters Parameters(Mesh, Platform, 0, false);
			if (!IMeshBuilderModule::GetForRunningPlatform().BuildSkeletalMesh(Parameters))
			{
				Add(TEXT("ERROR: the engine couldn't build the model."));
				return nullptr;
			}
			Mesh->CalculateInvRefMatrices();

			// The game's skeleton gets the extra bones only in memory, as the engine does whenever such a model is opened.
			UPackage* SkeletonPackage = Skeleton->GetOutermost();
			const bool bWasDirty = SkeletonPackage->IsDirty();
			if (!Skeleton->MergeAllBonesToBoneTree(Mesh))
			{
				Warn(FString::Printf(TEXT("the model's bones don't fit %s; animations may look wrong."), *Skeleton->GetName()));
			}
			SkeletonPackage->SetDirtyFlag(bWasDirty);
			Mesh->SetSkeleton(Skeleton);

			if (UPhysicsAsset* Physics = Cast<UPhysicsAsset>(ReadLink("PhysicsAsset", UPhysicsAsset::StaticClass())))
			{
				Mesh->SetPhysicsAsset(Physics);
				if (Result.Packages.Contains(Physics->GetOutermost()))
				{
					Physics->SetPreviewMesh(Mesh);
				}
			}
			ImportCloth(Package, Source, UsedSections, Mesh);
		}
		Mesh->MarkPackageDirty();

		Add(FString::Printf(TEXT("%s: %d triangles, %d bones, %d material slots, %d cloth pieces"), *Mesh->GetName(), Data.Faces.Num(),
			Mesh->GetRefSkeleton().GetNum(), Mesh->GetMaterials().Num(), Mesh->GetMeshClothingAssets().Num()));
		if (Data.bHasVertexColors)
		{
			Add(TEXT("the colors painted on the model were kept."));
		}
		if (DoubledTriangles > 0)
		{
			Add(FString::Printf(TEXT("two-sided materials: %d back faces were added to the model instead."), DoubledTriangles));
		}
		if (LeftOut > 0)
		{
			Add(FString::Printf(TEXT("left out %d invisible helper shape(s) the cloth was made from."), LeftOut));
		}
		return Mesh;
	}

	void FImporter::ImportCloth(const OldPack::FPackage& Package, const OldPack::FMesh& Source, const TArray<int32>& UsedSections, USkeletalMesh* Mesh)
	{
		const OldPack::FExport& MainExport = Package.Exports[Package.MainExport()];
		OldPack::FCursor Value;
		if (!Package.FindProperty(MainExport, "MeshClothingAssets", Value))
		{
			return;
		}
		TArray<int32> AssetExports;
		const size_t Count = Value.GetCount(4);
		for (size_t Index = 0; Index < Count; ++Index)
		{
			AssetExports.Add(Value.Get<int32_t>() - 1);
		}

		for (int32 AssetIndex = 0; AssetIndex < AssetExports.Num(); ++AssetIndex)
		{
			const int32 ExportIndex = AssetExports[AssetIndex];
			if (ExportIndex < 0 || static_cast<size_t>(ExportIndex) >= Package.Exports.size())
			{
				continue;
			}
			const OldPack::FExport& Export = Package.Exports[ExportIndex];
			const FString Name = ToFString(Export.Name);
			UClass* Class = FindClass(Export.Class);
			if (!Class || !Class->IsChildOf(UClothingAssetCommon::StaticClass()))
			{
				Warn(FString::Printf(TEXT("cloth %s is of an unknown kind, left out."), *Name));
				continue;
			}

			// Where it was attached in the mod.
			int32 MaterialIndex = INDEX_NONE;
			for (int32 Index = 0; Index < UsedSections.Num(); ++Index)
			{
				const OldPack::FSection& Section = Source.Sections[UsedSections[Index]];
				if (Section.bHasCloth && Section.ClothAsset == AssetIndex)
				{
					MaterialIndex = Index;
					break;
				}
			}
			if (MaterialIndex == INDEX_NONE)
			{
				Add(FString::Printf(TEXT("cloth %s wasn't used by the model, left out."), *Name));
				continue;
			}

			UClothingAssetCommon* Cloth = NewObject<UClothingAssetCommon>(Mesh, Class, FName(*Name), RF_Transactional);
			CurrentPackage = &Package;
			CurrentExports.Reset();
			CurrentExports.Add(ExportIndex, Cloth);
			TArray<UObject*> Objects;
			TArray<int32> Exports;
			CreateSubobjects(Package, ExportIndex, Cloth, Objects, Exports);
			for (int32 Index = 0; Index < Objects.Num(); ++Index)
			{
				ReadProperties(Objects[Index], Package, Package.Exports[Exports[Index]]);
			}
			ReadProperties(Cloth, Package, Export);
			CurrentPackage = nullptr;
			CurrentExports.Reset();

			for (auto It = Cloth->ClothConfigs.CreateIterator(); It; ++It)
			{
				if (!It.Value())
				{
					It.RemoveCurrent();
				}
			}
			Cloth->LodMap.Reset();
			if (Cloth->LodData.Num() == 0 || Cloth->LodData[0].PhysicalMeshData.Vertices.Num() == 0)
			{
				Warn(FString::Printf(TEXT("cloth %s couldn't be read."), *Name));
				continue;
			}
			// The painted masks aren't stored in a packed mod; they are made again from the values in use.
			for (FClothLODDataCommon& Lod : Cloth->LodData)
			{
				Lod.PointWeightMaps.Reset();
				for (const TPair<uint32, FPointWeightMap>& Weights : Lod.PhysicalMeshData.WeightMaps)
				{
					if (Weights.Value.Num() > 0)
					{
						FPointWeightMap& Mask = Lod.PointWeightMaps.AddDefaulted_GetRef();
						Mask.Initialize(Weights.Value, Weights.Key);
						Mask.Name = FName(*FString::Printf(TEXT("Mask_%u"), Weights.Key));
					}
				}
			}
			Cloth->RefreshBoneMapping(Mesh);
			Mesh->AddClothingAsset(Cloth);

			FSkeletalMeshLODModel& Model = Mesh->GetImportedModel()->LODModels[0];
			const int32 SectionIndex = Model.Sections.IndexOfByPredicate([MaterialIndex](const FSkelMeshSection& Section)
			{
				return Section.MaterialIndex == MaterialIndex && Section.ChunkedParentSectionIndex == INDEX_NONE;
			});
			if (SectionIndex == INDEX_NONE || !Cloth->BindToSkeletalMesh(Mesh, 0, SectionIndex, 0))
			{
				Warn(FString::Printf(TEXT("cloth %s couldn't be attached; apply it by hand in the model's editor."), *Name));
				continue;
			}
			int32 ClothIndex = INDEX_NONE;
			Mesh->GetMeshClothingAssets().Find(Cloth, ClothIndex);
			FSkelMeshSourceSectionUserData& UserData = Model.UserSectionsData.FindOrAdd(Model.Sections[SectionIndex].OriginalDataSectionIndex);
			UserData.CorrespondClothAssetIndex = static_cast<int16>(ClothIndex);
			UserData.ClothingData.AssetGuid = Cloth->GetAssetGuid();
			UserData.ClothingData.AssetLodIndex = 0;
		}
	}

	bool FImporter::Run(const FString& TocFile)
	{
		FString Name = FPaths::GetBaseFilename(TocFile);
		Name.RemoveFromStart(TEXT("z_"));
		Name.RemoveFromEnd(TEXT("_P"));
		int32 Underscore = INDEX_NONE;
		if (Name.FindLastChar(TEXT('_'), Underscore) && Underscore > 0 && Name.Mid(Underscore + 1).IsNumeric())
		{
			Name.LeftInline(Underscore);
		}
		Result.Name = CleanAssetName(Name);
		Result.Folder = GetDefault<UEditPartMakerSettings>()->ImportFolder.Path / Result.Name;
		if (Result.Name.IsEmpty() || !Result.Folder.StartsWith(TEXT("/Game/")) || !FPackageName::IsValidLongPackageName(Result.Folder))
		{
			Add(TEXT("ERROR: the import folder in the settings has to be under /Game/."));
			return false;
		}
		const FString MeshName = Result.Folder / (TEXT("SK_") + Result.Name);
		if (FPackageName::DoesPackageExist(MeshName) || FindPackage(nullptr, *MeshName))
		{
			Add(FString::Printf(TEXT("ERROR: %s was imported before. Delete the part first (Delete part...) to import it again."), *Result.Folder));
			return false;
		}

		FScopedSlowTask Progress(4.f, FText::Format(LOCTEXT("Importing", "Importing {0}..."), FText::FromString(Result.Name)));
		Progress.MakeDialog();
		Progress.EnterProgressFrame(1.f, LOCTEXT("Reading", "Unpacking the mod with retoc..."));
		if (!OpenPack(TocFile))
		{
			return false;
		}
		MeshPackage = FindMesh();
		if (!MeshPackage)
		{
			Add(TEXT("ERROR: this mod has no character model, so it can't become an edit part."));
			return false;
		}
		Result.OldMesh = ToFString(MeshPackage->Name);
		MeshFolder = FPackageName::GetLongPackagePath(Result.OldMesh);
		FString ThumbnailPackage;
		for (const OldPack::FPackage& Package : Pack.GetPackages())
		{
			const FString PackageName = ToFString(Package.Name);
			Result.bReplacesBody |= PackageName.Contains(TEXT("/Chara/Body/")) && PackageName.Contains(TEXT("/Material/"));
			if (FPackageName::GetShortName(PackageName).StartsWith(TEXT("T_Thumb")))
			{
				ThumbnailPackage = PackageName;
			}
		}

		Progress.EnterProgressFrame(2.f, LOCTEXT("Building", "Making textures, materials and the model..."));
		USkeletalMesh* Mesh = ImportMesh(*MeshPackage);
		if (!Mesh)
		{
			return false;
		}
		Result.Mesh = Mesh;

		if (!ThumbnailPackage.IsEmpty())
		{
			Result.OldThumbnail = FPackageName::GetShortName(ThumbnailPackage);
			Result.Thumbnail = ImportTexture(*Pack.FindPackage(ToStd(ThumbnailPackage)), Result.Folder / (TEXT("T_Thumb_") + Result.Name));
		}
		else
		{
			Warn(TEXT("the mod has no thumbnail; the default one is used."));
		}

		Progress.EnterProgressFrame(1.f, LOCTEXT("Saving", "Saving..."));
		Add(FString::Printf(TEXT("%d materials and %d textures in %s"), Materials, Textures, *Result.Folder));
		if (Dummies > 0)
		{
			Add(FString::Printf(TEXT("made %d stand-in(s) for game assets this project didn't have; they are never packaged."), Dummies));
		}
		FEditorFileUtils::PromptForCheckoutAndSave(Result.Packages, false, false);
		return true;
	}
}

void OldModImporter::MakeSharedMaterials(TArray<FString>& Log)
{
	FResult Result;
	FImporter Importer(Result, Log);
	Importer.GetHairMaterial(false);
}

bool OldModImporter::Import(const FString& TocFile, FResult& Out, TArray<FString>& Log)
{
	FImporter Importer(Out, Log);
	return Importer.Run(TocFile);
}

void OldModImporter::FillRequest(const FEditPartMakerTables& Tables, const FResult& Result, FPartRequest& Request, TArray<FString>& Log)
{
	const UEditPartMakerSettings* Settings = GetDefault<UEditPartMakerSettings>();
	Request = FPartRequest();
	Request.Mesh = Result.Mesh;
	Request.RowName = Result.Name;
	Request.Label = Result.Name.Replace(TEXT("_"), TEXT(" ")).ToUpper();
	Request.WAName = TEXT("WA_") + Result.Name;
	Request.FaceType = TEXT("Default");
	Request.Attire = TEXT("Any");
	Request.Gender = Result.OldMesh.Contains(TEXT("/Female/")) ? TEXT("FemaleOnly") : Result.OldMesh.Contains(TEXT("/Male/")) ? TEXT("MaleOnly") : TEXT("Any");
	Request.ThumbnailPath = Result.Thumbnail.IsValid() ? Result.Thumbnail->GetPathName() : Settings->DefaultThumbnail.ToString();
	EditPartMaker::SuggestIds(Tables, FString(), Request.PartsID, Request.UnlockID);
	if (Tables.Parts && Tables.Parts->GetRowStruct())
	{
		// Imported before: keep its IDs, so that saved wrestlers still find the part.
		if (const uint8* Existing = Tables.Parts->FindRowUnchecked(FName(*Request.RowName)))
		{
			int64 Value = 0;
			if (AEWTables::GetInt(Tables.Parts->GetRowStruct(), Existing, TEXT("PartsID"), Value)) Request.PartsID = static_cast<int32>(Value);
			if (AEWTables::GetInt(Tables.Parts->GetRowStruct(), Existing, TEXT("UnlockItemId"), Value)) Request.UnlockID = static_cast<int32>(Value);
			Request.bOverwrite = true;
			Log.Add(FString::Printf(TEXT("row %s exists already: its IDs are kept and it will be updated."), *Request.RowName));
		}
	}

	if (Result.bReplacesBody)
	{
		Request.Slot = TEXT("Suits");
		Request.WACategory = Settings->WholeBodyCategory;
		Log.Add(TEXT("a whole wrestler: made as a suit that hides the body. Wear it with HEAD (INVISIBLE)."));
		return;
	}

	// A single piece of clothing: slot and category of the part it replaced.
	auto Short = [](const FString& Text)
	{
		int32 Colon = INDEX_NONE;
		return Text.FindLastChar(TEXT(':'), Colon) ? Text.Mid(Colon + 1) : Text;
	};
	Request.Slot = TEXT("Suits");
	Request.WACategory = TEXT("None");
	if (Tables.PartsList && Tables.PartsList->GetRowStruct() && !Result.OldThumbnail.IsEmpty())
	{
		const UScriptStruct* Struct = Tables.PartsList->GetRowStruct();
		for (const TPair<FName, uint8*>& Row : Tables.PartsList->GetRowMap())
		{
			if (!AEWTables::GetAsText(Struct, Row.Value, TEXT("ThumbnailTexture")).Contains(Result.OldThumbnail))
			{
				continue;
			}
			Request.Slot = Short(AEWTables::GetAsText(Struct, Row.Value, TEXT("EditSlot")));
			Request.Gender = Short(AEWTables::GetAsText(Struct, Row.Value, TEXT("GenderCondition")));
			Request.FaceType = Short(AEWTables::GetAsText(Struct, Row.Value, TEXT("FaceTypeCondition")));
			FString Category = AEWTables::GetAsText(Struct, Row.Value, TEXT("CommpatiablePartsCategory"));
			FString Rest;
			if (Category.Split(TEXT("Name=\""), nullptr, &Rest) && Rest.Split(TEXT("\""), &Category, nullptr))
			{
				Request.CompatibleCategory = Category;
				Request.WACategory = Category == TEXT("---") ? FString(TEXT("None")) : Category;
			}
			Log.Add(FString::Printf(TEXT("slot and category taken from %s, which the mod replaced."), *Row.Key.ToString()));
			return;
		}
	}
	Log.Add(TEXT("warning: the part it replaced wasn't found; check slot and category."));
}

void OldModImporter::Unload(const FResult& Result)
{
	TArray<UPackage*> Packages;
	for (UPackage* Package : Result.Packages)
	{
		if (Package && !Package->IsDirty())
		{
			Packages.Add(Package);
		}
	}
	UPackageTools::UnloadPackages(Packages);
}

#undef LOCTEXT_NAMESPACE
