#include "AEWPackaging.h"
#include "AEWDummies.h"
#include "AEWModdingSettings.h"
#include "AEWOriginals.h"
#include "AEWStandalone.h"
#include "AssetRegistryModule.h"
#include "Engine/PrimaryAssetLabel.h"
#include "FileUtilities/ZipArchiveWriter.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "Misc/MessageDialog.h"
#include "DerivedDataCacheInterface.h"
#include "DesktopPlatformModule.h"
#include "IDesktopPlatform.h"
#include "EditorStyleSet.h"
#include "FileHelpers.h"
#include "IUATHelperModule.h"
#include "UnrealEdMisc.h"
#include "Editor.h"
#include "Settings/EditorExperimentalSettings.h"
#include "Settings/ProjectPackagingSettings.h"
#include "Framework/Application/SlateApplication.h"

#define LOCTEXT_NAMESPACE "AEWPackageOutput"

namespace
{
	FString CleanName(const FString& In)
	{
		FString Out;
		for (const TCHAR C : In.TrimStartAndEnd())
		{
			Out.AppendChar(FChar::IsAlnum(C) || C == TEXT('_') || C == TEXT('-') || C == TEXT('.') ? C : TEXT('_'));
		}
		return Out;
	}

	bool ParseChunkFile(const FString& FileName, int32& OutChunk)
	{
		if (!FileName.StartsWith(TEXT("pakchunk")))
		{
			return false;
		}
		int32 Index = 8;
		FString Digits;
		while (Index < FileName.Len() && FChar::IsDigit(FileName[Index]))
		{
			Digits.AppendChar(FileName[Index++]);
		}
		if (Digits.IsEmpty() || Index >= FileName.Len() || FileName[Index] != TEXT('-'))
		{
			return false;
		}
		OutChunk = FCString::Atoi(*Digits);
		return true;
	}
}

namespace AEWPackaging
{
	FString CleanModName(const FString& In)
	{
		return CleanName(In);
	}

	FString UatLogPath()
	{
		FString Engine = FPaths::ConvertRelativePathToFull(FPaths::RootDir());
		Engine.RemoveFromEnd(TEXT("/"));
		Engine.ReplaceInline(TEXT(":"), TEXT(""));
		Engine.ReplaceInline(TEXT("/"), TEXT("+"));
		Engine.ReplaceInline(TEXT("\\"), TEXT("+"));
		Engine.ReplaceInline(TEXT(" "), TEXT("+"));
		return FPlatformMisc::GetEnvironmentVariable(TEXT("APPDATA")) / TEXT("Unreal Engine/AutomationTool/Logs") / Engine / TEXT("Log.txt");
	}

	static FString Tail(const FString& Path, int64 Bytes)
	{
		TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*Path, FILEREAD_AllowWrite));
		if (!Reader)
		{
			return FString();
		}
		const int64 Size = Reader->TotalSize();
		const int64 Start = FMath::Max<int64>(0, Size - Bytes);
		TArray<uint8> Data;
		Data.SetNumUninitialized(Size - Start);
		Reader->Seek(Start);
		Reader->Serialize(Data.GetData(), Data.Num());
		Data.Add(0);
		return FString(UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(Data.GetData())));
	}

	static FString ValueAfter(const FString& Text, const FString& Key)
	{
		const int32 At = Text.Find(Key);
		if (At == INDEX_NONE)
		{
			return FString();
		}
		FString Rest = Text.Mid(At + Key.Len());
		int32 End = INDEX_NONE;
		if (Rest.FindChar(TEXT('\n'), End))
		{
			Rest.LeftInline(End);
		}
		return Rest.TrimStartAndEnd();
	}

	bool UatLogShowsSuccess(const FString& Path)
	{
		return Tail(Path, 400).Contains(TEXT("ExitCode=0 (Success)"));
	}

	FString OutputFolderFor(const FString& PackageFolder)
	{
		FString OutDir = Settings()->PackagedModsFolder.Path.TrimStartAndEnd();
		if (OutDir.IsEmpty())
		{
			OutDir = PackageFolder.IsEmpty() ? FPaths::ProjectSavedDir() / TEXT("PackagedMods") : PackageFolder / TEXT("Mods");
		}
		return FPaths::ConvertRelativePathToFull(OutDir);
	}

	static FString NewestPaksFolder(const FString& Root, const FString& Skip)
	{
		TArray<FString> Found;
		IFileManager::Get().FindFilesRecursive(Found, *Root, TEXT("pakchunk*"), true, false);
		FString PaksDir;
		FDateTime Newest = FDateTime::MinValue();
		FString SkipDir = FPaths::ConvertRelativePathToFull(Skip);
		const FString RootDir = FPaths::ConvertRelativePathToFull(Root);
		if (!SkipDir.IsEmpty() && (FPaths::IsSamePath(RootDir, SkipDir) || FPaths::IsUnderDirectory(RootDir, SkipDir)))
		{
			SkipDir.Reset();
		}
		for (const FString& File : Found)
		{
			int32 Chunk = 0;
			const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::GetPath(File));
			if (!ParseChunkFile(FPaths::GetCleanFilename(File), Chunk) || (!SkipDir.IsEmpty() && FPaths::IsUnderDirectory(Dir, SkipDir)))
			{
				continue;
			}
			const FDateTime T = IFileManager::Get().GetTimeStamp(*File);
			if (T > Newest)
			{
				Newest = T;
				PaksDir = Dir;
			}
		}
		return PaksDir;
	}

	bool FindLastPackagePaks(FString& OutPaksDir, FString& OutArchiveDir, bool& bOutMove, TArray<FString>& Log)
	{
		const FString UatLog = UatLogPath();
		if (!UatLogShowsSuccess(UatLog))
		{
			Log.Add(TEXT("No successful packaging run found in ") + UatLog);
			return false;
		}
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *UatLog, FFileHelper::EHashOptions::None, FILEREAD_AllowWrite))
		{
			Log.Add(TEXT("Could not read ") + UatLog);
			return false;
		}
		FString FirstLine = Text.Left(4000);
		FirstLine.ReplaceInline(TEXT("\\"), TEXT("/"));
		const FString Project = FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath());
		if (!FirstLine.Contains(TEXT("BuildCookRun")) || !FirstLine.Contains(Project, ESearchCase::IgnoreCase))
		{
			Log.Add(TEXT("The last packaging run wasn't for this project."));
			return false;
		}
		FString StageDir = ValueAfter(Text, TEXT("BaseStageDirectory="));
		const FString ArchiveDir = ValueAfter(Text, TEXT("BaseArchiveDirectory="));
		if (StageDir.IsEmpty())
		{
			StageDir = FPaths::ProjectSavedDir() / TEXT("StagedBuilds");
		}
		const FString OutDir = OutputFolderFor(ArchiveDir);
		FString PaksDir;
		if (!ArchiveDir.IsEmpty())
		{
			const FString Standard = FPaths::ConvertRelativePathToFull(ArchiveDir / TEXT("WindowsNoEditor") / FApp::GetProjectName() / TEXT("Content") / TEXT("Paks"));
			TArray<FString> Chunks;
			IFileManager::Get().FindFiles(Chunks, *(Standard / TEXT("pakchunk*")), true, false);
			PaksDir = Chunks.Num() > 0 ? Standard : NewestPaksFolder(ArchiveDir, OutDir);
		}
		const bool bMove = !PaksDir.IsEmpty();
		if (!bMove)
		{
			PaksDir = NewestPaksFolder(StageDir, OutDir);
		}
		if (PaksDir.IsEmpty())
		{
			Log.Add(TEXT("No pakchunk files found under ") + (ArchiveDir.IsEmpty() ? StageDir : ArchiveDir));
			return false;
		}
		OutPaksDir = PaksDir;
		OutArchiveDir = ArchiveDir;
		bOutMove = bMove;
		return true;
	}

	int32 ProcessLastPackage(TArray<FString>& Log)
	{
		FString PaksDir;
		FString ArchiveDir;
		bool bMove = false;
		if (!FindLastPackagePaks(PaksDir, ArchiveDir, bMove, Log))
		{
			return -1;
		}
		return ProcessPackagedChunks(PaksDir, ArchiveDir, Log, bMove);
	}

	static bool WriteZip(const FString& ZipPath, const TArray<FString>& Members, TArray<FString>& Log)
	{
		IFileManager& FM = IFileManager::Get();
		FM.Delete(*ZipPath, false, true, true);
		IFileHandle* Handle = FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*ZipPath);
		if (!Handle)
		{
			Log.Add(TEXT("warning: could not write ") + ZipPath);
			return false;
		}
		bool bAll = true;
		{
			FZipArchiveWriter Zip(Handle);
			for (const FString& Member : Members)
			{
				TArray<uint8> Data;
				if (FFileHelper::LoadFileToArray(Data, *Member))
				{
					Zip.AddFile(FPaths::GetCleanFilename(Member), Data, FM.GetTimeStamp(*Member));
				}
				else
				{
					bAll = false;
					Log.Add(TEXT("warning: could not read ") + Member);
				}
			}
		}
		return bAll;
	}

	// README.txt for a mod's zip: which files go into the game, and that the tables pak doesn't.
	static FString ModReadme(const FString& Mod, const TArray<FString>& Paks, const FString& TablesPak)
	{
		TArray<FString> Lines;
		Lines.Add(Mod);
		Lines.Add(FString());
		Lines.Add(FString::Printf(TEXT("DO NOT put %s in your ~mods folder."), *TablesPak));
		Lines.Add(TEXT("It replaces whole game tables, so other mods stop working."));
		Lines.Add(FString());
		Lines.Add(TEXT("How to install:"));
		int32 Step = 1;
		if (Paks.Num() > 0)
		{
			Lines.Add(FString::Printf(TEXT("%d. Copy these files to AEWFightForever\\Content\\Paks\\~mods:"), Step++));
			for (const FString& Pak : Paks)
			{
				Lines.Add(TEXT("     ") + Pak);
			}
		}
		Lines.Add(FString::Printf(TEXT("%d. In AEW Table Merger, choose Add mods and pick this zip."), Step++));
		Lines.Add(FString::Printf(TEXT("%d. Import the mod's rows, then choose Build %s."), Step++, *EssentialsPak()));
		return FString::Join(Lines, TEXT("\r\n")) + TEXT("\r\n");
	}

	int32 ProcessStandaloneChunks(const FString& PaksFolder, const FString& OutDir, const FString& ZipName, const TArray<int32>& ModChunks, const FString& TablesPak, const FDateTime& NotBefore, TArray<FString>& Log, bool bMove)
	{
		const UAEWModdingSettings* S = Settings();
		IFileManager& FM = IFileManager::Get();

		TMap<int32, FString> Names;
		if (!TablesPak.IsEmpty())
		{
			Names.Add(EssentialsChunk(), TablesPak);
		}
		for (const int32 Chunk : ModChunks)
		{
			FString Name;
			for (const FAEWChunkOutput& Out : S->ChunkOutputs)
			{
				if (Out.ChunkId == Chunk)
				{
					Name = CleanName(Out.Name);
				}
			}
			if (Name.IsEmpty())
			{
				Name = FString::Printf(TEXT("pakchunk%d-WindowsNoEditor"), Chunk);
			}
			else if (!Name.EndsWith(TEXT("_P")))
			{
				Name += TEXT("_P");
			}
			Names.Add(Chunk, Name);
		}

		const FString Stage = OutDir / ZipName;
		FM.DeleteDirectory(*Stage, false, true);
		FM.MakeDirectory(*Stage, true);

		TArray<FString> Files;
		FM.FindFiles(Files, *(PaksFolder / TEXT("pakchunk*")), true, false);
		TArray<FString> Members;
		TSet<int32> Found;
		for (const FString& File : Files)
		{
			int32 Chunk = 0;
			const FString* Name = ParseChunkFile(File, Chunk) ? Names.Find(Chunk) : nullptr;
			if (!Name)
			{
				continue;
			}
			const FString Source = PaksFolder / File;
			if (FM.GetTimeStamp(*Source) < NotBefore)
			{
				continue;
			}
			const FString Target = Stage / *Name + TEXT(".") + FPaths::GetExtension(File);
			const bool bOk = bMove ? FM.Move(*Target, *Source, true, true) : FM.Copy(*Target, *Source, true, true) == COPY_OK;
			if (!bOk)
			{
				Log.Add(FString::Printf(TEXT("warning: could not %s %s to %s"), bMove ? TEXT("move") : TEXT("copy"), *File, *Target));
				continue;
			}
			Members.Add(Target);
			Found.Add(Chunk);
		}
		for (const TPair<int32, FString>& Pair : Names)
		{
			if (Found.Contains(Pair.Key))
			{
				continue;
			}
			if (Pair.Key == EssentialsChunk())
			{
				Log.Add(FString::Printf(TEXT("No %s: none of its tables were needed."), *Pair.Value));
			}
			else
			{
				Log.Add(FString::Printf(TEXT("warning: no new pakchunk%d (%s) in %s"), Pair.Key, *Pair.Value, *PaksFolder));
			}
		}
		if (Members.Num() == 0)
		{
			FM.DeleteDirectory(*Stage, false, true);
			return 0;
		}
		Members.Sort();
		for (const FString& Member : Members)
		{
			if (Member.EndsWith(TEXT(".utoc")))
			{
				AEWOriginals::AddTo(Member, Log);
			}
		}
		if (Found.Contains(EssentialsChunk()) && TablesPak != EssentialsPak())
		{
			TArray<FString> Paks;
			for (const FString& Member : Members)
			{
				if (FPaths::GetBaseFilename(Member) != TablesPak)
				{
					Paks.Add(FPaths::GetCleanFilename(Member));
				}
			}
			const FString Readme = Stage / TEXT("README.txt");
			if (FFileHelper::SaveStringToFile(ModReadme(ZipName, Paks, TablesPak), *Readme, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			{
				Members.Add(Readme);
			}
			else
			{
				Log.Add(TEXT("warning: could not write ") + Readme);
			}
		}
		TArray<FString> Short;
		for (const FString& Member : Members)
		{
			Short.Add(FPaths::GetCleanFilename(Member));
		}
		if (!S->bArchivePackagedChunks)
		{
			Log.Add(FString::Printf(TEXT("%s: %s"), *Stage, *FString::Join(Short, TEXT(", "))));
			return Members.Num();
		}
		const FString ZipPath = OutDir / ZipName + TEXT(".zip");
		if (WriteZip(ZipPath, Members, Log))
		{
			FM.DeleteDirectory(*Stage, false, true);
			Log.Add(FString::Printf(TEXT("%s.zip: %s"), *ZipName, *FString::Join(Short, TEXT(", "))));
		}
		else
		{
			Log.Add(FString::Printf(TEXT("Files left in %s: %s"), *Stage, *FString::Join(Short, TEXT(", "))));
		}
		return Members.Num();
	}

	static TSet<int32> ChunksNotCooked()
	{
		TSet<int32> Labelled;
		TSet<int32> Cooked;
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();
		TArray<FAssetData> Labels;
		Registry.GetAssetsByClass(UPrimaryAssetLabel::StaticClass()->GetFName(), Labels, true);
		for (const FAssetData& A : Labels)
		{
			const UPrimaryAssetLabel* Label = Cast<UPrimaryAssetLabel>(A.GetAsset());
			if (!Label || Label->Rules.ChunkId <= 0)
			{
				continue;
			}
			Labelled.Add(Label->Rules.ChunkId);
			if (Label->Rules.CookRule != EPrimaryAssetCookRule::NeverCook && Label->Rules.CookRule != EPrimaryAssetCookRule::DevelopmentCook)
			{
				Cooked.Add(Label->Rules.ChunkId);
			}
		}
		return Labelled.Difference(Cooked);
	}

	int32 ProcessPackagedChunks(const FString& PaksFolder, const FString& PackageFolder, TArray<FString>& Log, bool bMove)
	{
		const UAEWModdingSettings* S = Settings();
		IFileManager& FM = IFileManager::Get();
		const bool bRename = S->bRenamePackagedChunks;
		const bool bArchive = S->bArchivePackagedChunks;

		const FString OutDir = OutputFolderFor(PackageFolder);
		FM.MakeDirectory(*OutDir, true);

		TArray<FString> Files;
		FM.FindFiles(Files, *(PaksFolder / TEXT("pakchunk*")), true, false);

		TMap<int32, const FAEWChunkOutput*> Names;
		for (const FAEWChunkOutput& Out : S->ChunkOutputs)
		{
			if (Out.ChunkId > 0 && (!Out.Name.IsEmpty() || !Out.Zip.IsEmpty()))
			{
				Names.Add(Out.ChunkId, &Out);
			}
		}

		FAEWChunkOutput Essentials;
		Essentials.ChunkId = EssentialsChunk();
		Essentials.Name = EssentialsPak();
		Essentials.Zip = Essentials.Name.LeftChop(2);
		Names.Add(Essentials.ChunkId, &Essentials);

		const TSet<int32> Skip = ChunksNotCooked();
		TSet<int32> Skipped;

		TMap<FString, TArray<FString>> Zips;
		TArray<FString> Loose;
		TSet<int32> Done;
		int32 Removed = 0;
		for (const FString& File : Files)
		{
			int32 Chunk = 0;
			if (!ParseChunkFile(File, Chunk) || Chunk == 0)
			{
				continue;
			}
			if (Skip.Contains(Chunk))
			{
				Skipped.Add(Chunk);
				continue;
			}
			const FAEWChunkOutput* const* Found = Names.Find(Chunk);
			const FString Name = bRename && Found ? (*Found)->Name : FString();
			const FString ZipName = Found && !(*Found)->Zip.IsEmpty() ? (*Found)->Zip
				: (Found && !(*Found)->Name.IsEmpty() ? (*Found)->Name : FString::Printf(TEXT("pakchunk%d"), Chunk));
			const FString Base = Name.IsEmpty() ? FPaths::GetBaseFilename(File) : (Name.EndsWith(TEXT("_P")) ? Name : Name + TEXT("_P"));
			const FString Source = PaksFolder / File;
			const FString Target = OutDir / Base + TEXT(".") + FPaths::GetExtension(File);
			FM.Delete(*Target, false, true, true);
			const bool bOk = bMove ? FM.Move(*Target, *Source, true, true) : FM.Copy(*Target, *Source, true, true) == COPY_OK;
			if (!bOk)
			{
				Log.Add(FString::Printf(TEXT("warning: could not %s %s to %s"), bMove ? TEXT("move") : TEXT("copy"), *File, *Target));
				continue;
			}
			if (bMove)
			{
				++Removed;
			}
			Zips.FindOrAdd(ZipName).Add(Target);
			Loose.Add(Target);
			Done.Add(Chunk);
		}

		for (const FString& File : Loose)
		{
			if (File.EndsWith(TEXT(".utoc")))
			{
				AEWOriginals::AddTo(File, Log);
			}
		}

		TArray<FString> ZipNames;
		if (bArchive)
		{
			Zips.GetKeys(ZipNames);
			ZipNames.Sort();
			for (const FString& ZipName : ZipNames)
			{
				TArray<FString>& Members = Zips[ZipName];
				Members.Sort();
				const FString ZipPath = OutDir / ZipName + TEXT(".zip");
				FM.Delete(*ZipPath, false, true, true);
				IFileHandle* Handle = FPlatformFileManager::Get().GetPlatformFile().OpenWrite(*ZipPath);
				if (!Handle)
				{
					Log.Add(TEXT("warning: could not write ") + ZipPath);
					continue;
				}
				bool bAll = true;
				{
					FZipArchiveWriter Zip(Handle);
					for (const FString& Member : Members)
					{
						TArray<uint8> Data;
						if (FFileHelper::LoadFileToArray(Data, *Member))
						{
							Zip.AddFile(FPaths::GetCleanFilename(Member), Data, FM.GetTimeStamp(*Member));
						}
						else
						{
							bAll = false;
							Log.Add(TEXT("warning: could not read ") + Member);
						}
					}
				}
				TArray<FString> Short;
				for (const FString& Member : Members)
				{
					Short.Add(FPaths::GetCleanFilename(Member));
					if (bAll)
					{
						FM.Delete(*Member, false, true, true);
						Loose.Remove(Member);
					}
				}
				Log.Add(FString::Printf(TEXT("%s.zip: %s"), *ZipName, *FString::Join(Short, TEXT(", "))));
			}
		}
		for (const FString& File : Loose)
		{
			Log.Add(TEXT("File: ") + FPaths::GetCleanFilename(File));
		}
		if (Removed > 0)
		{
			Log.Add(FString::Printf(TEXT("Moved %d file(s) out of %s"), Removed, *PaksFolder));
		}
		if (Skipped.Num() > 0)
		{
			TArray<int32> List = Skipped.Array();
			List.Sort();
			TArray<FString> Ids;
			for (int32 Id : List)
			{
				Ids.Add(FString::FromInt(Id));
			}
			Log.Add(TEXT("Left in place (not cooked): chunk ") + FString::Join(Ids, TEXT(", ")));
		}
		Log.Insert(bArchive
			? FString::Printf(TEXT("Packaged mods: %d chunk(s) into %d archive(s) in %s"), Done.Num(), ZipNames.Num(), *OutDir)
			: FString::Printf(TEXT("Packaged mods: %d chunk(s) in %s"), Done.Num(), *OutDir), 0);
		FFileHelper::SaveStringArrayToFile(Log, *(OutDir / TEXT("PackagedMods.txt")));
		return Done.Num();
	}

	bool ChoosePackageFolder(FString& OutFolder)
	{
		UProjectPackagingSettings* PS = GetMutableDefault<UProjectPackagingSettings>();
		if (PS->StagingDirectory.Path.IsEmpty())
		{
			PS->StagingDirectory.Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		}
		IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
		if (!Desktop)
		{
			return false;
		}
		const void* Parent = nullptr;
		if (FSlateApplication::IsInitialized())
		{
			Parent = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
		}
		return Desktop->OpenDirectoryDialog(Parent, LOCTEXT("PackageFolder", "Package project...").ToString(), PS->StagingDirectory.Path, OutFolder);
	}

	bool PackageProject()
	{
		const FText Title = LOCTEXT("PackageTitle", "Package Project");
		if (GEditor && GEditor->PlayWorld)
		{
			FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("PackagePIE", "Stop Play In Editor first."), &Title);
			return false;
		}
		if (AEWStandalone::IsRunning())
		{
			FMessageDialog::Open(EAppMsgType::Ok, LOCTEXT("PackageBusy", "Standalone mods are being packaged. Wait for that run to finish, or stop it."), &Title);
			return false;
		}
		if (Settings()->bPackageStandalone)
		{
			return AEWStandalone::PackageAll();
		}
		MergeOldTableLabels();
		TArray<UPackage*> Changed;
		ApplyEssentialLabels(Changed);
		if (!FEditorFileUtils::SaveDirtyPackages(true, true, true, false, false, false))
		{
			return false;
		}
		FString Folder;
		if (!ChoosePackageFolder(Folder))
		{
			return false;
		}
		return LaunchPackage(Folder, true);
	}

	bool LaunchPackage(const FString& Folder, bool bAllowBuild)
	{
		TArray<FString> Dummies;
		AEWDummies::FindCookable(Dummies);
		if (Dummies.Num() > 0)
		{
			const int32 Count = Dummies.Num();
			Dummies.SetNum(FMath::Min(Count, 10));
			FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(FString::Printf(
				TEXT("Not packaged: %d dummy asset(s) would be packaged and replace the game's own. Move the labelled assets in their folder to a folder of their own.\n\n%s"),
				Count, *FString::Join(Dummies, TEXT("\n")))));
			return false;
		}
		UProjectPackagingSettings* PS = GetMutableDefault<UProjectPackagingSettings>();
		PS->StagingDirectory.Path = Folder;
		PS->SaveConfig();

		const UProjectPackagingSettings::FConfigurationInfo& Config = UProjectPackagingSettings::ConfigurationInfo[PS->BuildConfiguration];
		FString Options;
		if (PS->FullRebuild && bAllowBuild)
		{
			Options += TEXT(" -clean");
		}
		if (PS->bCompressed)
		{
			Options += TEXT(" -compressed");
		}
		if (PS->bSkipEditorContent)
		{
			Options += TEXT(" -SkipCookingEditorContent");
		}
		if (FDerivedDataCacheInterface* DDC = GetDerivedDataCache())
		{
			Options += FString::Printf(TEXT(" -ddc=%s"), DDC->GetGraphName());
		}
		if (PS->bUseIoStore)
		{
			Options += TEXT(" -iostore");
			PS->UsePakFile = true;
		}
		if (PS->UsePakFile)
		{
			Options += TEXT(" -pak");
		}
		if (PS->bUseIoStore)
		{
			Options += TEXT(" -iostore");
		}
		if (PS->bMakeBinaryConfig)
		{
			Options += TEXT(" -makebinaryconfig");
		}
		if (PS->IncludePrerequisites)
		{
			Options += TEXT(" -prereqs");
		}
		if (!PS->ApplocalPrerequisitesDirectory.Path.IsEmpty())
		{
			Options += FString::Printf(TEXT(" -applocaldirectory=\"%s\""), *PS->ApplocalPrerequisitesDirectory.Path);
		}
		else if (PS->IncludeAppLocalPrerequisites)
		{
			Options += TEXT(" -applocaldirectory=\"$(EngineDir)/Binaries/ThirdParty/AppLocalDependencies\"");
		}
		if (PS->ForDistribution)
		{
			Options += TEXT(" -distribution");
		}
		if (!PS->IncludeDebugFiles)
		{
			Options += TEXT(" -nodebuginfo");
		}
		if (PS->bGenerateChunks)
		{
			Options += TEXT(" -manifests");
		}
		Options += TEXT(" -targetplatform=Win64");
		const bool bBuild = PS->Build == EProjectPackagingBuild::Always || PS->Build == EProjectPackagingBuild::IfProjectHasCode
			|| (PS->Build == EProjectPackagingBuild::IfEditorWasBuiltLocally && !FApp::GetEngineIsPromotedBuild());
		if (bBuild && bAllowBuild)
		{
			Options += TEXT(" -build");
		}
		if (PS->IncludeCrashReporter)
		{
			Options += TEXT(" -CrashReporter");
		}
		const int32 Cookers = GetDefault<UEditorExperimentalSettings>()->MultiProcessCooking;
		if (Cookers > 0)
		{
			Options += FString::Printf(TEXT(" -NumCookersToSpawn=%d"), Cookers);
		}
		const FTargetInfo* Target = PS->GetBuildTargetInfo();
		if (!Target)
		{
			Options += FString::Printf(TEXT(" -clientconfig=%s"), LexToString(Config.Configuration));
		}
		else if (Target->Type == EBuildTargetType::Server)
		{
			Options += FString::Printf(TEXT(" -target=%s -serverconfig=%s"), *Target->Name, LexToString(Config.Configuration));
		}
		else
		{
			Options += FString::Printf(TEXT(" -target=%s -clientconfig=%s"), *Target->Name, LexToString(Config.Configuration));
		}

		const FString Project = FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath());
		const FString CommandLine = FString::Printf(TEXT("-ScriptsForProject=\"%s\" BuildCookRun -nocompileeditor%s -nop4 -project=\"%s\" -cook -stage -archive -archivedirectory=\"%s\" -package -ue4exe=\"%s\" %s -utf8output"),
			*Project,
			FApp::IsEngineInstalled() ? TEXT(" -installed") : TEXT(""),
			*Project,
			*PS->StagingDirectory.Path,
			*FUnrealEdMisc::Get().GetExecutableForCommandlets(),
			*Options);

		IUATHelperModule::Get().CreateUatTask(CommandLine, LOCTEXT("Windows64", "Windows (64-bit)"), LOCTEXT("PackagingProjectTaskName", "Packaging project"), LOCTEXT("PackagingTaskName", "Packaging"), FEditorStyle::GetBrush(TEXT("MainFrame.PackageProject")));
		return true;
	}
}

#undef LOCTEXT_NAMESPACE
