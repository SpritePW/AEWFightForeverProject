#include "AEWGameLook.h"
#include "AEWArenaMakerSettings.h"

#include "Components/PrimitiveComponent.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceConstant.h"
#include "MaterialShared.h"
#include "Misc/PackageName.h"
#include "StaticParameterSet.h"
#include "TextureResource.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"

DEFINE_LOG_CATEGORY_STATIC(LogAEWGameLook, Log, All);

namespace
{
	constexpr int32 LargestMip = 2048;
	constexpr int64 TextureBudget = 2048ll * 1024 * 1024;

	enum class ELookRole : uint8
	{
		None,
		Color,
		Normal,
		Packed,
		Glow
	};

	struct FLookParameter
	{
		FName Name;
		UTexture2D* Texture = nullptr;
	};

	TMap<TWeakObjectPtr<UMaterial>, TSharedPtr<TStrongObjectPtr<UMaterial>>> StandIns;
	TSet<TWeakObjectPtr<UMaterialInstanceConstant>> DoneInstances;
	TSet<TWeakObjectPtr<UTexture2D>> DoneTextures;
	TArray<TWeakObjectPtr<UTexture2D>> TextureQueue;
	TArray<TWeakObjectPtr<UMaterialInterface>> MaterialQueue;
	TSet<TWeakObjectPtr<UMaterialInterface>> SeenMaterials;
	double LookScanAt = 0.0;
	int64 TextureBytes = 0;
	bool bBudgetLogged = false;
	int32 SharpCount = 0;
	int32 StandInCount = 0;
	FDelegateHandle LookTicker;
	FDelegateHandle LookMapOpened;
	FDelegateHandle LookLevelAdded;
	FDelegateHandle LookActorAdded;

	bool IsGameCopyAsset(const UObject* Asset)
	{
		return Asset && Asset->GetOutermost()->HasAnyPackageFlags(PKG_FilterEditorOnly);
	}

	int64 TextureBlockSize(EPixelFormat Format)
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

	bool SharpenTexture(UTexture2D* Texture)
	{
		if (!IsGameCopyAsset(Texture) || !Texture->PlatformData || Texture->PlatformData->VTData)
		{
			return false;
		}
		TIndirectArray<FTexture2DMipMap>& Mips = Texture->PlatformData->Mips;
		const int64 BlockBytes = TextureBlockSize(Texture->PlatformData->PixelFormat);
		if (BlockBytes == 0 || Mips.Num() == 0 || !(Mips[0].BulkData.GetBulkDataFlags() & BULKDATA_PayloadInSeperateFile))
		{
			return false;
		}
		Texture->WaitForPendingInitOrStreaming();

		const FString BulkFile = FPackageName::LongPackageNameToFilename(Texture->GetOutermost()->GetName(), TEXT(".ubulk"));
		TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*BulkFile));
		if (!Reader)
		{
			return false;
		}
		struct FMipCopy
		{
			int32 SizeX = 0;
			int32 SizeY = 0;
			TArray64<uint8> Data;
		};
		TArray<FMipCopy> Copies;
		int64 Total = 0;
		for (int32 Index = 0; Index < Mips.Num(); ++Index)
		{
			FTexture2DMipMap& Mip = Mips[Index];
			if (Copies.Num() == 0 && FMath::Max(Mip.SizeX, Mip.SizeY) > LargestMip && Index + 1 < Mips.Num())
			{
				continue;
			}
			const int64 Size = Mip.BulkData.GetBulkDataSize();
			const int64 Wanted = static_cast<int64>((Mip.SizeX + 3) / 4) * ((Mip.SizeY + 3) / 4) * BlockBytes;
			if (Size != Wanted)
			{
				break;
			}
			FMipCopy Copy;
			Copy.SizeX = Mip.SizeX;
			Copy.SizeY = Mip.SizeY;
			Copy.Data.SetNumUninitialized(Size);
			if (Mip.BulkData.GetBulkDataFlags() & BULKDATA_PayloadInSeperateFile)
			{
				const int64 Offset = Mip.BulkData.GetBulkDataOffsetInFile();
				if (Offset < 0 || Offset + Size > Reader->TotalSize())
				{
					break;
				}
				Reader->Seek(Offset);
				Reader->Serialize(Copy.Data.GetData(), Size);
				if (Reader->IsError())
				{
					break;
				}
			}
			else
			{
				void* Small = nullptr;
				Mip.BulkData.GetCopy(&Small, false);
				if (!Small)
				{
					break;
				}
				FMemory::Memcpy(Copy.Data.GetData(), Small, Size);
				FMemory::Free(Small);
			}
			Total += Size;
			Copies.Add(MoveTemp(Copy));
		}
		if (Copies.Num() == 0)
		{
			return false;
		}

		Texture->ReleaseResource();
		FlushRenderingCommands();
		Mips.Empty(Copies.Num());
		for (const FMipCopy& Copy : Copies)
		{
			FTexture2DMipMap* Mip = new FTexture2DMipMap();
			Mips.Add(Mip);
			Mip->SizeX = Copy.SizeX;
			Mip->SizeY = Copy.SizeY;
			Mip->BulkData.Lock(LOCK_READ_WRITE);
			void* Data = Mip->BulkData.Realloc(Copy.Data.Num());
			FMemory::Memcpy(Data, Copy.Data.GetData(), Copy.Data.Num());
			Mip->BulkData.Unlock();
		}
		Texture->PlatformData->SizeX = Copies[0].SizeX;
		Texture->PlatformData->SizeY = Copies[0].SizeY;
		Texture->NeverStream = true;
		Texture->UpdateResource();
		TextureBytes += Total;
		return true;
	}

	ELookRole RoleOf(const FName Parameter, const UTexture2D* Texture)
	{
		const FString Name = Parameter.ToString().ToLower();
		const FString File = Texture ? Texture->GetName().ToLower() : FString();
		if (Name.Contains(TEXT("blend")) || Name.Contains(TEXT("mask")) || Name.Contains(TEXT("detail")))
		{
			return ELookRole::None;
		}
		if (Name.Contains(TEXT("emis")) || File.EndsWith(TEXT("_emi")))
		{
			return ELookRole::Glow;
		}
		if (Name.Contains(TEXT("roughness")) || File.EndsWith(TEXT("_orm")))
		{
			return ELookRole::Packed;
		}
		if (Name.Contains(TEXT("normal")) || File.EndsWith(TEXT("_n")) || File.EndsWith(TEXT("_nml")))
		{
			return ELookRole::Normal;
		}
		if (Name.Contains(TEXT("base")) || Name.Contains(TEXT("color")) || Name.Contains(TEXT("diffuse")) || Name.Contains(TEXT("albedo")) || File.EndsWith(TEXT("_col")))
		{
			return ELookRole::Color;
		}
		return ELookRole::None;
	}

	UMaterial* MakeStandIn(UMaterial* Base, UMaterialInstanceConstant* Top)
	{
		const EBlendMode Blend = Top->GetBlendMode();
		if (Base->MaterialDomain != MD_Surface || (Blend != BLEND_Opaque && Blend != BLEND_Masked && Blend != BLEND_Translucent))
		{
			return nullptr;
		}
		TMap<ELookRole, FLookParameter> Found;
		TMap<ELookRole, int32> Best;
		for (TObjectIterator<UMaterialInstanceConstant> It; It; ++It)
		{
			if (It->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject) || It->GetBaseMaterial() != Base)
			{
				continue;
			}
			for (const FTextureParameterValue& Value : It->TextureParameterValues)
			{
				UTexture2D* Texture = Cast<UTexture2D>(Value.ParameterValue);
				const ELookRole Role = Texture ? RoleOf(Value.ParameterInfo.Name, Texture) : ELookRole::None;
				if (Role == ELookRole::None)
				{
					continue;
				}
				const FString Name = Value.ParameterInfo.Name.ToString();
				int32 Score = 1;
				if (Role == ELookRole::Color)
				{
					Score = Name.Equals(TEXT("Base_Color"), ESearchCase::IgnoreCase) || Name.Equals(TEXT("BaseColor"), ESearchCase::IgnoreCase) ? 3
						: Name.Contains(TEXT("Base")) ? 2 : 1;
				}
				else if (Role == ELookRole::Normal)
				{
					Score = Name.Equals(TEXT("Normal"), ESearchCase::IgnoreCase) ? 2 : 1;
				}
				int32& BestScore = Best.FindOrAdd(Role);
				if (Score > BestScore)
				{
					BestScore = Score;
					FLookParameter& Entry = Found.FindOrAdd(Role);
					Entry.Name = Value.ParameterInfo.Name;
					Entry.Texture = Texture;
				}
			}
		}
		if (!Found.Contains(ELookRole::Color))
		{
			return nullptr;
		}

		const bool bUnlit = Base->GetShadingModels().IsUnlit();
		UMaterial* StandIn = NewObject<UMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
		StandIn->BlendMode = Blend;
		StandIn->TwoSided = Top->IsTwoSided();
		StandIn->OpacityMaskClipValue = Top->GetOpacityMaskClipValue();
		StandIn->SetShadingModel(bUnlit ? MSM_Unlit : MSM_DefaultLit);
		StandIn->bUsedWithSkeletalMesh = Base->bUsedWithSkeletalMesh;
		StandIn->bUsedWithMorphTargets = Base->bUsedWithMorphTargets;
		StandIn->bUsedWithClothing = Base->bUsedWithClothing;
		StandIn->bUsedWithInstancedStaticMeshes = Base->bUsedWithInstancedStaticMeshes;
		StandIn->bUsedWithSplineMeshes = Base->bUsedWithSplineMeshes;

		TMap<ELookRole, UMaterialExpressionTextureSampleParameter2D*> Nodes;
		int32 Row = 0;
		for (const TPair<ELookRole, FLookParameter>& Pair : Found)
		{
			UMaterialExpressionTextureSampleParameter2D* Node = NewObject<UMaterialExpressionTextureSampleParameter2D>(StandIn, NAME_None, RF_Transient);
			Node->Material = StandIn;
			Node->ParameterName = Pair.Value.Name;
			Node->Texture = Pair.Value.Texture;
			Node->AutoSetSampleType();
			Node->ExpressionGUID = FGuid::NewGuid();
			Node->MaterialExpressionEditorX = -400;
			Node->MaterialExpressionEditorY = 300 * Row++;
			StandIn->Expressions.Add(Node);
			Nodes.Add(Pair.Key, Node);
		}
		UMaterialExpressionTextureSampleParameter2D* Color = Nodes.FindRef(ELookRole::Color);
		if (bUnlit)
		{
			StandIn->EmissiveColor.Connect(0, Color);
		}
		else
		{
			StandIn->BaseColor.Connect(0, Color);
		}
		if (Blend == BLEND_Masked)
		{
			StandIn->OpacityMask.Connect(4, Color);
		}
		else if (Blend == BLEND_Translucent)
		{
			StandIn->Opacity.Connect(4, Color);
		}
		if (!bUnlit)
		{
			if (UMaterialExpressionTextureSampleParameter2D* Normal = Nodes.FindRef(ELookRole::Normal))
			{
				StandIn->Normal.Connect(0, Normal);
			}
			if (UMaterialExpressionTextureSampleParameter2D* Packed = Nodes.FindRef(ELookRole::Packed))
			{
				StandIn->AmbientOcclusion.Connect(1, Packed);
				StandIn->Roughness.Connect(2, Packed);
				StandIn->Metallic.Connect(3, Packed);
			}
			if (UMaterialExpressionTextureSampleParameter2D* Glow = Nodes.FindRef(ELookRole::Glow))
			{
				StandIn->EmissiveColor.Connect(0, Glow);
			}
		}
		StandIn->PostEditChange();
		return StandIn;
	}

	void QueueTexture(UTexture* Texture)
	{
		UTexture2D* Texture2D = Cast<UTexture2D>(Texture);
		if (IsGameCopyAsset(Texture2D) && !DoneTextures.Contains(Texture2D))
		{
			DoneTextures.Add(Texture2D);
			TextureQueue.Add(Texture2D);
		}
	}

	void PreviewMaterial(UMaterialInterface* Material)
	{
		TArray<UMaterialInstance*> Chain;
		UMaterialInterface* Step = Material;
		while (UMaterialInstance* Instance = Cast<UMaterialInstance>(Step))
		{
			if (Chain.Contains(Instance))
			{
				return;
			}
			Chain.Add(Instance);
			for (const FTextureParameterValue& Value : Instance->TextureParameterValues)
			{
				QueueTexture(Value.ParameterValue);
			}
			Step = Instance->Parent;
		}
		UMaterial* Base = Cast<UMaterial>(Step);
		if (!Base)
		{
			return;
		}
		for (UObject* Used : Base->GetReferencedTextures())
		{
			QueueTexture(Cast<UTexture>(Used));
		}
		UMaterialInstanceConstant* Top = Chain.Num() > 0 ? Cast<UMaterialInstanceConstant>(Chain.Last()) : nullptr;
		if (!IsGameCopyAsset(Top))
		{
			return;
		}

		UMaterial* StandIn = nullptr;
		if (IsGameCopyAsset(Base))
		{
			const TSharedPtr<TStrongObjectPtr<UMaterial>>* Known = StandIns.Find(Base);
			if (!Known)
			{
				StandIn = MakeStandIn(Base, Top);
				StandIns.Add(Base, MakeShared<TStrongObjectPtr<UMaterial>>(StandIn));
				StandInCount += StandIn ? 1 : 0;
			}
			else
			{
				StandIn = (*Known)->Get();
			}
			if (!StandIn)
			{
				return;
			}
		}
		else if (!AEWGameLook::IsStandIn(Base))
		{
			return;
		}

		FMaterialUpdateContext Update;
		for (int32 Index = Chain.Num() - 1; Index >= 0; --Index)
		{
			UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Chain[Index]);
			if (!IsGameCopyAsset(Instance) || DoneInstances.Contains(Instance))
			{
				continue;
			}
			UPackage* Package = Instance->GetOutermost();
			const bool bWasDirty = Package->IsDirty();
			if (StandIn && Instance == Top)
			{
				Instance->SetParentEditorOnly(StandIn, false);
			}
			FMaterialInstanceBasePropertyOverrides NoOverrides;
			Instance->UpdateStaticPermutation(FStaticParameterSet(), NoOverrides, true, &Update);
			Package->SetDirtyFlag(bWasDirty);
			DoneInstances.Add(Instance);
		}
	}

	bool IsLookedAt(const UWorld* World)
	{
		return World && (World->WorldType == EWorldType::Editor || World->WorldType == EWorldType::EditorPreview);
	}

	void ScanWorlds()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (!IsLookedAt(World))
			{
				continue;
			}
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				TInlineComponentArray<UPrimitiveComponent*> Parts(*It);
				for (const UPrimitiveComponent* Part : Parts)
				{
					TArray<UMaterialInterface*> Used;
					Part->GetUsedMaterials(Used);
					for (UMaterialInterface* Material : Used)
					{
						if (Material && !SeenMaterials.Contains(Material))
						{
							SeenMaterials.Add(Material);
							MaterialQueue.Add(Material);
						}
					}
				}
			}
		}
	}

	void LookScanSoon()
	{
		LookScanAt = FPlatformTime::Seconds() + 1.5;
	}

	bool LookTick(float)
	{
		if (!GEditor || GEditor->PlayWorld || GIsSavingPackage || GIsSlowTask || IsGarbageCollecting() || !GetDefault<UAEWArenaMakerSettings>()->bShowGameLook)
		{
			return true;
		}
		if (LookScanAt > 0.0 && FPlatformTime::Seconds() >= LookScanAt)
		{
			LookScanAt = 0.0;
			ScanWorlds();
		}
		if (MaterialQueue.Num() == 0 && TextureQueue.Num() == 0)
		{
			return true;
		}
		const double Until = FPlatformTime::Seconds() + 0.1;
		while (MaterialQueue.Num() > 0 && FPlatformTime::Seconds() < Until)
		{
			if (UMaterialInterface* Material = MaterialQueue.Pop(false).Get())
			{
				PreviewMaterial(Material);
			}
		}
		while (TextureQueue.Num() > 0 && FPlatformTime::Seconds() < Until)
		{
			if (TextureBytes >= TextureBudget)
			{
				if (!bBudgetLogged)
				{
					UE_LOG(LogAEWGameLook, Warning, TEXT("stopped at %lld MB of game textures; %d more stay blurred"), TextureBytes / (1024 * 1024), TextureQueue.Num());
					bBudgetLogged = true;
				}
				TextureQueue.Empty();
				break;
			}
			if (UTexture2D* Texture = TextureQueue.Pop(false).Get())
			{
				SharpCount += SharpenTexture(Texture) ? 1 : 0;
			}
		}
		if (MaterialQueue.Num() == 0 && TextureQueue.Num() == 0)
		{
			UE_LOG(LogAEWGameLook, Display, TEXT("game look in the editor: %d textures at full size (%lld MB), %d stand-in materials"), SharpCount, TextureBytes / (1024 * 1024), StandInCount);
			GEditor->RedrawLevelEditingViewports(true);
		}
		return true;
	}
}

bool AEWGameLook::IsStandIn(const UMaterialInterface* Material)
{
	const UMaterial* Base = Cast<UMaterial>(Material);
	if (!Base || Base->GetOutermost() != GetTransientPackage())
	{
		return false;
	}
	for (const TPair<TWeakObjectPtr<UMaterial>, TSharedPtr<TStrongObjectPtr<UMaterial>>>& Pair : StandIns)
	{
		if (Pair.Value->Get() == Base)
		{
			return true;
		}
	}
	return false;
}

void AEWGameLook::Startup()
{
	if (IsRunningCommandlet() || !FApp::CanEverRender())
	{
		return;
	}
	LookMapOpened = FEditorDelegates::OnMapOpened.AddLambda([](const FString&, bool) { LookScanSoon(); });
	LookLevelAdded = FWorldDelegates::LevelAddedToWorld.AddLambda([](ULevel*, UWorld*) { LookScanSoon(); });
	LookTicker = FTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float DeltaTime)
	{
		if (!LookActorAdded.IsValid() && GEngine)
		{
			LookActorAdded = GEngine->OnLevelActorAdded().AddLambda([](AActor*) { LookScanSoon(); });
		}
		return LookTick(DeltaTime);
	}), 0.25f);
	LookScanSoon();
}

void AEWGameLook::Shutdown()
{
	FEditorDelegates::OnMapOpened.Remove(LookMapOpened);
	FWorldDelegates::LevelAddedToWorld.Remove(LookLevelAdded);
	if (LookActorAdded.IsValid() && GEngine)
	{
		GEngine->OnLevelActorAdded().Remove(LookActorAdded);
	}
	if (LookTicker.IsValid())
	{
		FTicker::GetCoreTicker().RemoveTicker(LookTicker);
		LookTicker.Reset();
	}
	StandIns.Empty();
}
