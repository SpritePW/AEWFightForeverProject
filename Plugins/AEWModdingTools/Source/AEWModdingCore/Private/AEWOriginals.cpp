#include "AEWOriginals.h"
#include "OldPackages/PakAdd.h"

#include "AssetRegistryModule.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Hash/CityHash.h"
#include "Interfaces/IPluginManager.h"
#include "Materials/Material.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "UObject/PackageId.h"

namespace AEWOriginals
{
	static FString FromStd(const std::string& In)
	{
		return FString(UTF8_TO_TCHAR(In.c_str()));
	}

	static std::string ToStd(const FString& In)
	{
		return std::string(TCHAR_TO_UTF8(*In));
	}

	static bool ReadFile(const FString& File, PakAdd::FBytes& Out)
	{
		TArray<uint8> Data;
		if (!FFileHelper::LoadFileToArray(Data, *File, FILEREAD_Silent))
		{
			return false;
		}
		Out.assign(Data.GetData(), Data.GetData() + Data.Num());
		return true;
	}

	static bool WriteFile(const FString& File, const PakAdd::FBytes& Data, uint32 Flags)
	{
		TUniquePtr<FArchive> Writer(IFileManager::Get().CreateFileWriter(*File, Flags));
		if (!Writer)
		{
			return false;
		}
		Writer->Serialize(const_cast<uint8*>(Data.data()), static_cast<int64>(Data.size()));
		return Writer->Close();
	}

	FString BundledRetoc()
	{
		if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("AEWModdingTools")))
		{
			const FString Bundled = FPaths::ConvertRelativePathToFull(Plugin->GetBaseDir() / TEXT("ThirdParty/Retoc/retoc.exe"));
			if (FPaths::FileExists(Bundled))
			{
				return Bundled;
			}
		}
		return FString();
	}

	bool Store(UMaterialInterface* StandIn, const FString& OriginalPath, const FString& ChunkFolder, const FString& Chunk, TArray<FString>& Log)
	{
		const FString Short = FPackageName::GetShortName(OriginalPath);
		const auto Fail = [&Log, &Short](const FString& Why)
		{
			Log.AddUnique(FString::Printf(TEXT("warning: the mod's own %s couldn't be kept (%s); what uses it will look wrong in the game."), *Short, *Why));
			return false;
		};

		std::string Id;
		TArray<FString> Headers;
		IFileManager::Get().FindFiles(Headers, *(ChunkFolder / TEXT("*0a")), true, false);
		PakAdd::FBytes Header;
		if (!PakAdd::FromHex(ToStd(Chunk), Id) || Id.size() != 12 || Headers.Num() != 1 || !ReadFile(ChunkFolder / Headers[0], Header))
		{
			return Fail(TEXT("the mod's container header is missing"));
		}
		uint64 PackageId = 0;
		FMemory::Memcpy(&PackageId, Id.data(), sizeof(PackageId));
		PakAdd::FPackage Package;
		std::string Error;
		if (!PakAdd::FindEntry(Header, PackageId, Package, Error))
		{
			return Fail(FromStd(Error));
		}
		Package.Name = ToStd(OriginalPath);

		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(ChunkFolder / (Chunk.Left(16) + TEXT("*"))), true, false);
		Files.Sort();
		for (const FString& File : Files)
		{
			PakAdd::FChunk Part;
			if (!PakAdd::FromHex(ToStd(File), Part.Id) || Part.Id.size() != 12 || !ReadFile(ChunkFolder / File, Part.Data))
			{
				return Fail(TEXT("its files couldn't be read"));
			}
			Package.Chunks.push_back(Part);
		}
		for (const uint64_t Import : Package.Imports)
		{
			const FString Link = FromStd(PakAdd::ToHex(std::string(reinterpret_cast<const char*>(&Import), sizeof(Import))));
			if (FPaths::FileExists(ChunkFolder / (Link + TEXT("00000002"))))
			{
				Log.AddUnique(FString::Printf(TEXT("warning: the mod's own %s also uses other files of the mod; those aren't taken along."), *Short));
			}
		}

		PakAdd::FBytes Data;
		PakAdd::Save(Package, Data);
		StandIn->RemoveUserDataOfClass(UAEWOriginalMaterial::StaticClass());
		UAEWOriginalMaterial* Original = NewObject<UAEWOriginalMaterial>(StandIn, NAME_None, RF_Public);
		Original->OriginalPath = OriginalPath;
		Original->Data.Append(Data.data(), static_cast<int32>(Data.size()));
		StandIn->AddAssetUserData(Original);
		StandIn->MarkPackageDirty();
		Log.Add(FString::Printf(TEXT("%s: the mod's own material is kept inside %s and goes into the pak when you package."), *Short, *StandIn->GetOutermost()->GetName()));
		return true;
	}

	bool AddTo(const FString& TocFile, TArray<FString>& Log)
	{
		const FString Pak = FPaths::GetBaseFilename(TocFile);
		const FString DataFile = FPaths::ChangeExtension(TocFile, TEXT("ucas"));
		const auto Fail = [&Log, &Pak](const FString& Why)
		{
			Log.Add(FString::Printf(TEXT("warning: the original materials couldn't be put into %s: %s."), *Pak, *Why));
			return false;
		};

		PakAdd::FContainer Container;
		if (!ReadFile(TocFile, Container.Toc))
		{
			return Fail(TEXT("the .utoc file couldn't be read"));
		}
		TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*DataFile));
		if (!Reader)
		{
			return Fail(TEXT("the .ucas file couldn't be read"));
		}
		Container.DataSize = static_cast<uint64_t>(Reader->TotalSize());
		Container.ContentRoot = ToStd(FString::Printf(TEXT("../../../%s/Content/"), FApp::GetProjectName()));
		Container.ReadData = [&Reader](uint64_t Offset, uint32_t Size, PakAdd::FBytes& Out)
		{
			if (Offset + Size > static_cast<uint64_t>(Reader->TotalSize()))
			{
				return false;
			}
			Out.resize(Size);
			Reader->Seek(static_cast<int64>(Offset));
			Reader->Serialize(Out.data(), Size);
			return !Reader->IsError();
		};
		Container.Unpack = [&TocFile](const std::string& ChunkId, PakAdd::FBytes& Out)
		{
			const FString Retoc = BundledRetoc();
			if (Retoc.IsEmpty())
			{
				return false;
			}
			const FString Temp = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("OldMods") / FGuid::NewGuid().ToString() + TEXT(".header"));
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(Temp), true);
			const FString Parameters = FString::Printf(TEXT("get \"%s\" %s \"%s\""), *FPaths::ConvertRelativePathToFull(TocFile), *FromStd(ChunkId), *Temp);
			int32 ReturnCode = -1;
			FString Output;
			FString Errors;
			const bool bRead = FPlatformProcess::ExecProcess(*Retoc, *Parameters, &ReturnCode, &Output, &Errors) && ReturnCode == 0 && ReadFile(Temp, Out);
			IFileManager::Get().Delete(*Temp, false, true, true);
			return bRead;
		};
		Container.Sha1 = [](const PakAdd::FBytes& Data, uint8_t (&OutHash)[20])
		{
			FSHA1::HashBuffer(Data.data(), Data.size(), OutHash);
		};

		// Only the materials this pak has or links to are loaded.
		TMap<uint64, FAssetData> Materials;
		TArray<FAssetData> Assets;
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get().GetAssetsByClass(UMaterial::StaticClass()->GetFName(), Assets, true);
		for (const FAssetData& Asset : Assets)
		{
			Materials.Add(FPackageId::FromName(Asset.PackageName).Value(), Asset);
		}
		const auto Find = [&Materials, &Log](uint64_t Id, PakAdd::FPackage& Out)
		{
			const FAssetData* Asset = Materials.Find(Id);
			UMaterialInterface* Material = Asset ? Cast<UMaterialInterface>(Asset->GetAsset()) : nullptr;
			const UAEWOriginalMaterial* Original = Material ? Cast<UAEWOriginalMaterial>(Material->GetAssetUserDataOfClass(UAEWOriginalMaterial::StaticClass())) : nullptr;
			if (!Original)
			{
				return false;
			}
			const FString PackageName = Asset->PackageName.ToString();
			std::string Why = "it is damaged";
			if (!PakAdd::Load(PakAdd::FBytes(Original->Data.GetData(), Original->Data.GetData() + Original->Data.Num()), Out)
				|| !PakAdd::Rename(Out, ToStd(PackageName), Id, [](const char* Text, uint32_t Size) { return static_cast<uint64_t>(CityHash64(Text, Size)); }, Why))
			{
				Log.Add(FString::Printf(TEXT("warning: the original inside %s can't be used: %s."), *PackageName, *FromStd(Why)));
				return false;
			}
			return true;
		};

		PakAdd::FBytes Toc;
		PakAdd::FBytes Tail;
		std::vector<std::string> Added;
		std::string Error;
		const bool bDone = PakAdd::Add(Container, Find, Toc, Tail, Added, Error);
		Reader.Reset();
		if (!bDone)
		{
			return Fail(FromStd(Error));
		}
		if (Added.empty())
		{
			return true;
		}
		// The data first: until the new .utoc is there, the old one is still right.
		if (!WriteFile(DataFile, Tail, FILEWRITE_Append) || !WriteFile(TocFile, Toc, 0))
		{
			return Fail(TEXT("the pak couldn't be written"));
		}
		for (const std::string& Name : Added)
		{
			Log.Add(FString::Printf(TEXT("%s: added the old mod's own %s."), *Pak, *FPackageName::GetShortName(FromStd(Name))));
		}
		return true;
	}
}
