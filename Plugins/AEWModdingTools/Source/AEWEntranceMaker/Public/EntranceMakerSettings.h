#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "EntranceMakerSettings.generated.h"

UCLASS(config = Editor, defaultconfig, meta = (DisplayName = "Entrance Maker"))
class AEWENTRANCEMAKER_API UEntranceMakerSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UEntranceMakerSettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	UPROPERTY(EditAnywhere, config, Category = "Assets", meta = (AllowedClasses = "Skeleton", ToolTip = "The animation is imported onto this skeleton."))
	FSoftObjectPath Skeleton;

	UPROPERTY(EditAnywhere, config, Category = "Assets", meta = (AllowedClasses = "LevelSequence", DisplayName = "Template Sequence", ToolTip = "Level Sequence copied for each new entrance (cameras, fades). It is stretched to the animation length."))
	FSoftObjectPath TemplateSequence;

	UPROPERTY(EditAnywhere, config, Category = "Assets", meta = (ContentDir, DisplayName = "Entrance Folder", ToolTip = "Each entrance gets <folder>/000_<ID>/ with the sequence, and FBX/ with the animation and montage."))
	FDirectoryPath EntranceFolder;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (AllowedClasses = "DataTable", DisplayName = "Entrance Table", ToolTip = "New entrance rows go here. Must be a parent of Base Entrance Table."))
	FSoftObjectPath EntranceTable;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (AllowedClasses = "DataTable", DisplayName = "Base Entrance Table", ToolTip = "Composite entrance table the game reads."))
	FSoftObjectPath BaseEntranceTable;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (AllowedClasses = "DataTable", DisplayName = "Unlock Table", ToolTip = "New unlock rows go here. Must be a parent of Base Unlock Table."))
	FSoftObjectPath UnlockTable;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (AllowedClasses = "DataTable", DisplayName = "Base Unlock Table", ToolTip = "Composite unlock table the game reads."))
	FSoftObjectPath BaseUnlockTable;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (DisplayName = "Entrance Template Row", ToolTip = "Row copied for the defaults of a new entrance row. Empty = the first stage entrance found."))
	FName EntranceTemplateRow;

	UPROPERTY(EditAnywhere, config, Category = "Tables", meta = (DisplayName = "Unlock Template Row", ToolTip = "Unlock row copied for a new entrance. Empty or missing = the first EntranceMotion item found."))
	FName UnlockTemplateRow;

	UPROPERTY(EditAnywhere, config, Category = "IDs")
	int32 FirstEntranceID = 9001;

	UPROPERTY(EditAnywhere, config, Category = "IDs")
	int32 LastEntranceID = 9999;

	UPROPERTY(EditAnywhere, config, Category = "IDs")
	int32 FirstUnlockID = 90000000;

	UPROPERTY(EditAnywhere, config, Category = "IDs")
	int32 LastUnlockID = 99999999;

	UPROPERTY(EditAnywhere, config, Category = "Sequence", meta = (ClampMin = "0.0", ToolTip = "Seconds before the end where the fade-out event is placed."))
	float FadeOutSeconds = 0.5f;

	UPROPERTY(EditAnywhere, config, Category = "Sequence", meta = (DisplayName = "Stretch Template", ToolTip = "Scale all keys and sections of the template to the new length. Off: only the end is moved."))
	bool bStretchTemplate = true;

	UPROPERTY(EditAnywhere, config, Category = "Defaults")
	FVector DefaultLocation = FVector(2437.f, 0.f, 87.f);

	UPROPERTY(EditAnywhere, config, Category = "Defaults")
	float DefaultYaw = 180.f;

	UPROPERTY(EditAnywhere, config, Category = "Defaults", meta = (DisplayName = "Save Changes Automatically"))
	bool bSaveChangesAutomatically = true;
};
