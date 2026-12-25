#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AEWModdingSettings.generated.h"

USTRUCT()
struct FAEWChunkOutput
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Chunk")
	int32 ChunkId = 0;

	UPROPERTY(EditAnywhere, Category = "Chunk", meta = (ToolTip = "Name the mod is shipped under. _P is added."))
	FString Name;

	UPROPERTY(EditAnywhere, Category = "Chunk", meta = (ToolTip = "Chunks with the same zip name share one archive."))
	FString Zip;
};

UCLASS(config = Editor, defaultconfig, meta = (DisplayName = "AEW Modding Tools"))
class AEWMODDINGCORE_API UAEWModdingSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAEWModdingSettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	UPROPERTY(EditAnywhere, config, Category = "Packaging", meta = (DisplayName = "First Chunk ID", ClampMin = "1", ToolTip = "New labels take the first free chunk ID from here."))
	int32 ChunkId = 14;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (DisplayName = "Data Tables Label", ToolTip = "Label for every packaged DataTable (composites, _Original and _New) and the arena enum."))
	FString DataTablesLabel;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (DisplayName = "Essentials Chunk ID", ClampMin = "1", ToolTip = "Chunk of Essentials_P: every table and the Essential Mods."))
	int32 EssentialsChunkId = 11;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (DisplayName = "Essentials Name", ToolTip = "File name of the pak with the tables and the essential mods. _P is added."))
	FString EssentialsName = TEXT("Essentials");

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (AllowedClasses = "PrimaryAssetLabel", DisplayName = "Essential Mods", ToolTip = "Labels of the mods that go into Essentials_P instead of a pak of their own. Their labels get the Essentials chunk."))
	TArray<FSoftObjectPath> EssentialLabels;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (ContentDir, DisplayName = "Table Folders", ToolTip = "Folders whose DataTables are labelled automatically."))
	TArray<FDirectoryPath> TableFolders;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (AllowedClasses = "DataTable", DisplayName = "Always Label Tables", ToolTip = "Game DataTables edited directly that must always be packaged."))
	TArray<FSoftObjectPath> AlwaysLabelTables;

	UPROPERTY(EditAnywhere, config, Category = "Packaged Mods", meta = (DisplayName = "Chunk Names", ToolTip = "Set in Cook > Package Project."))
	TArray<FAEWChunkOutput> ChunkOutputs;

	UPROPERTY(EditAnywhere, config, Category = "Packaged Mods", meta = (DisplayName = "Output Folder", ToolTip = "Where archives go. Empty = Mods in the package folder."))
	FDirectoryPath PackagedModsFolder;

	UPROPERTY(EditAnywhere, config, Category = "Packaged Mods", meta = (DisplayName = "Package Each Mod On Its Own", ToolTip = "Package Project cooks each mod separately; its zip gets a DataTables_P with only the tables and enums it changes, for the Table Merger. Off = one combined build: Essentials_P with every mod's rows, and the other mods' paks."))
	bool bPackageStandalone = true;

	UPROPERTY(EditAnywhere, config, Category = "Packaged Mods", meta = (DisplayName = "Rename Automatically", ToolTip = "Rename chunks to their file names after packaging."))
	bool bRenamePackagedChunks = true;

	UPROPERTY(EditAnywhere, config, Category = "Packaged Mods", meta = (DisplayName = "Archive Automatically", ToolTip = "Put chunks into their archives after packaging."))
	bool bArchivePackagedChunks = true;

};
