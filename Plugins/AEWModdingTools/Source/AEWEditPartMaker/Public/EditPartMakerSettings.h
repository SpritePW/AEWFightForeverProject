#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineTypes.h"
#include "EditPartMakerSettings.generated.h"

UCLASS(config = Editor, defaultconfig, meta = (DisplayName = "Edit Part Maker"))
class AEWEDITPARTMAKER_API UEditPartMakerSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UEditPartMakerSettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (AllowedClasses = "DataTable", DisplayName = "Parts Table", ToolTip = "New part rows go here. Must be a parent of Parts List Table."))
	FSoftObjectPath PartsTable;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (AllowedClasses = "DataTable", DisplayName = "Parts List Table", ToolTip = "Composite table the game reads."))
	FSoftObjectPath PartsListTable;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (AllowedClasses = "DataTable", DisplayName = "Unlock Table", ToolTip = "New unlock rows go here. Must be a parent of Base Unlock Table."))
	FSoftObjectPath UnlockTable;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (AllowedClasses = "DataTable", DisplayName = "Base Unlock Table", ToolTip = "Composite unlock table the game reads."))
	FSoftObjectPath BaseUnlockTable;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (AllowedClasses = "DataTable", DisplayName = "Category Table", ToolTip = "Categories offered for the WA."))
	FSoftObjectPath CategoryTable;

	UPROPERTY(EditAnywhere, config, Category = "Unlocks")
	FName UnlockTemplateRow;

	UPROPERTY(EditAnywhere, config, Category = "IDs")
	int32 FirstPartsID = 900000;

	UPROPERTY(EditAnywhere, config, Category = "IDs")
	int32 FirstUnlockID = 20000000;

	UPROPERTY(EditAnywhere, config, Category = "IDs")
	int32 LastUnlockID = 29999999;

	UPROPERTY(EditAnywhere, config, Category = "Defaults", meta = (AllowedClasses = "Texture2D"))
	FSoftObjectPath DefaultThumbnail;

	UPROPERTY(EditAnywhere, config, Category = "Defaults", meta = (DisplayName = "Save Changes Automatically", ToolTip = "Save the asset and tables when a part is made."))
	bool bSaveChangesAutomatically = true;

	UPROPERTY(EditAnywhere, config, Category = "Old Mods", meta = (FilePathFilter = "exe", DisplayName = "retoc", ToolTip = "Another retoc.exe to unpack old mods with. Empty = the one in the plugin."))
	FFilePath RetocPath;

	UPROPERTY(EditAnywhere, config, Category = "Old Mods", meta = (ContentDir, DisplayName = "Import Folder", ToolTip = "Every imported mod gets a folder of its own in here."))
	FDirectoryPath ImportFolder;

	UPROPERTY(EditAnywhere, config, Category = "Old Mods", meta = (DisplayName = "Whole Body Category", ToolTip = "Parts category for mods that replaced a whole wrestler. Has to hide the body."))
	FString WholeBodyCategory;

	UPROPERTY(EditAnywhere, config, Category = "Old Mods", meta = (DisplayName = "Material Swaps", ToolTip = "Parent materials to use instead of the ones an old mod asks for (package paths)."))
	TMap<FString, FString> MaterialSwaps;
};
