#include "SkinHairMatch.h"

#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

namespace SkinHairMatch
{
	namespace
	{
		const float SkinSpecular = 0.4f;
		const float HairSpecular = 0.23f;
		const float SkinRoughness = 0.52f;
		const float SkinRoughnessMin = 0.1f;
		const FLinearColor SkinTint(0.9896f, 0.9518f, 0.8917f, 1.f);

		UTexture2D* FindTexture(const UMaterialInstanceConstant* Instance, const TCHAR* Parameter)
		{
			for (const FTextureParameterValue& Value : Instance->TextureParameterValues)
			{
				if (Value.ParameterInfo.Name == FName(Parameter))
				{
					return Cast<UTexture2D>(Value.ParameterValue);
				}
			}
			return nullptr;
		}

		bool ReadPixels(UTexture2D* Texture, TArray64<uint8>& Out)
		{
			return Texture && Texture->Source.IsValid() && Texture->Source.GetFormat() == TSF_BGRA8 && Texture->Source.GetMipData(Out, 0) && Out.Num() >= 4;
		}

		float MedianRoughness(const TArray64<uint8>& Pixels)
		{
			int64 Counts[256] = { 0 };
			const int64 Total = Pixels.Num() / 4;
			for (int64 Pixel = 0; Pixel < Total; ++Pixel)
			{
				++Counts[Pixels[Pixel * 4 + 1]];
			}
			int64 Sum = 0;
			for (int32 Value = 0; Value < 256; ++Value)
			{
				Sum += Counts[Value];
				if (Sum * 2 >= Total)
				{
					return Value / 255.f;
				}
			}
			return 1.f;
		}

		bool FillSpecular(UTexture2D* Texture, TArray64<uint8>& Pixels, float Specular)
		{
			for (int64 Index = 3; Index < Pixels.Num(); Index += 4)
			{
				if (Pixels[Index] < 250)
				{
					return false;
				}
			}
			const uint8 Value = static_cast<uint8>(FMath::RoundToInt(Specular * 255.f));
			for (int64 Index = 3; Index < Pixels.Num(); Index += 4)
			{
				Pixels[Index] = Value;
			}
			const int32 Width = Texture->Source.GetSizeX();
			const int32 Height = Texture->Source.GetSizeY();
			Texture->PreEditChange(nullptr);
			Texture->Source.Init(Width, Height, 1, 1, TSF_BGRA8, Pixels.GetData());
			Texture->CompressionNoAlpha = false;
			Texture->PostEditChange();
			Texture->MarkPackageDirty();
			return true;
		}
	}

	bool Match(USkeletalMesh* Mesh, TArray<UPackage*>& Packages, TArray<FString>& Log)
	{
		if (!Mesh)
		{
			return false;
		}
		const FString Folder = FPackageName::GetLongPackagePath(Mesh->GetOutermost()->GetName()) + TEXT("/");
		TArray<UMaterialInstanceConstant*> Skins;
		TArray<UMaterialInstanceConstant*> Hairs;
		for (const FSkeletalMaterial& Slot : Mesh->GetMaterials())
		{
			UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Slot.MaterialInterface);
			const UMaterial* Master = Instance ? Instance->GetMaterial() : nullptr;
			if (!Master || !Instance->GetOutermost()->GetName().StartsWith(Folder) || Instance->GetOutermost()->HasAnyPackageFlags(PKG_FilterEditorOnly))
			{
				continue;
			}
			const FString Name = Master->GetName();
			if (Name == TEXT("MM_Char_Skin"))
			{
				Skins.AddUnique(Instance);
			}
			else if (Name == TEXT("MM_Hair") || Name == TEXT("MM_Hair_2"))
			{
				Hairs.AddUnique(Instance);
			}
		}
		if (Skins.Num() == 0 && Hairs.Num() == 0)
		{
			Log.Add(FString::Printf(TEXT("%s: no skin or hair materials of its own."), *Mesh->GetName()));
			return false;
		}

		const auto Fill = [&Folder, &Packages, &Log](UMaterialInstanceConstant* Instance, const TCHAR* Parameter, float Specular, TArray64<uint8>& Pixels)
		{
			UTexture2D* Texture = FindTexture(Instance, Parameter);
			if (!Texture || !Texture->GetOutermost()->GetName().StartsWith(Folder))
			{
				return false;
			}
			if (!ReadPixels(Texture, Pixels))
			{
				Log.Add(FString::Printf(TEXT("warning: %s can't be read; its shine stays as it is."), *Texture->GetName()));
				return false;
			}
			if (FillSpecular(Texture, Pixels, Specular))
			{
				Packages.AddUnique(Texture->GetOutermost());
				Log.Add(FString::Printf(TEXT("%s: had no specular in its alpha, now %.2f."), *Texture->GetName(), Specular));
			}
			return true;
		};

		int64 Largest = 0;
		float Roughness = 0.f;
		for (UMaterialInstanceConstant* Skin : Skins)
		{
			TArray64<uint8> Pixels;
			if (Fill(Skin, TEXT("ORMS"), SkinSpecular, Pixels) && Pixels.Num() > Largest)
			{
				Largest = Pixels.Num();
				Roughness = MedianRoughness(Pixels);
			}
		}
		const float RoughnessMax = Roughness > 0.f
			? FMath::Clamp(SkinRoughnessMin + (SkinRoughness - SkinRoughnessMin) / Roughness, 0.5f, 1.f) : 1.f;
		for (UMaterialInstanceConstant* Skin : Skins)
		{
			Skin->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("RoughnessMin")), SkinRoughnessMin);
			Skin->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("RoughnessMax")), RoughnessMax);
			Skin->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Tint_Color")), SkinTint);
			Skin->PostEditChange();
			Skin->MarkPackageDirty();
			Packages.AddUnique(Skin->GetOutermost());
		}
		for (UMaterialInstanceConstant* Hair : Hairs)
		{
			TArray64<uint8> Pixels;
			Fill(Hair, TEXT("aO/Roughness/Metallic/Specular"), HairSpecular, Pixels);
		}
		Log.Add(FString::Printf(TEXT("%s: %d skin and %d hair materials matched to the game's wrestlers (RoughnessMax %.2f)."),
			*Mesh->GetName(), Skins.Num(), Hairs.Num(), RoughnessMax));
		return true;
	}
}
