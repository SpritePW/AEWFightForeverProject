#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "AnimImporterSettings.generated.h"

UCLASS(config = Editor, defaultconfig, meta = (DisplayName = "Move Maker"))
class AEWANIMIMPORTER_API UAnimImporterSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UAnimImporterSettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	UPROPERTY(EditAnywhere, config, Category = "Assets", meta = (AllowedClasses = "Skeleton"))
	FSoftObjectPath Skeleton;

	UPROPERTY(EditAnywhere, config, Category = "Assets", meta = (AllowedClasses = "SkeletalMesh", DisplayName = "Preview Model", ToolTip = "Wrestler shown in the preview. Must use the skeleton above."))
	FSoftObjectPath PreviewModel;

	UPROPERTY(EditAnywhere, config, Category = "Assets", meta = (AllowedClasses = "SkeletalMesh", DisplayName = "Preview Opponent", ToolTip = "Opponent shown in the preview. Must use the skeleton above."))
	FSoftObjectPath PreviewOpponent;

	UPROPERTY(EditAnywhere, config, Category = "Assets", meta = (ContentDir, ToolTip = "Where the sets go."))
	FDirectoryPath OutputFolder;

	UPROPERTY(EditAnywhere, config, Category = "Assets", meta = (DisplayName = "Save Changes Automatically"))
	bool bSaveChangesAutomatically = true;

	UPROPERTY(EditAnywhere, config, Category = "IDs")
	int32 FirstMoveID = 4000;

	UPROPERTY(EditAnywhere, config, Category = "IDs")
	int32 LastMoveID = 9999;

	UPROPERTY(EditAnywhere, config, Category = "IDs")
	int32 FirstUnlockID = 80000000;

	UPROPERTY(EditAnywhere, config, Category = "IDs")
	int32 LastUnlockID = 89999999;
};
