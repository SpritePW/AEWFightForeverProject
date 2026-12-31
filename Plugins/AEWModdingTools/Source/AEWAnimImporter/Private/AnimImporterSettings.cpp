#include "AnimImporterSettings.h"

UAnimImporterSettings::UAnimImporterSettings()
{
	Skeleton = FSoftObjectPath(TEXT("/Game/GameData/Resources/Models/WrestlerData/Elite_Roster_Base_Male/SKEL_Elite_Roster_Base_Male.SKEL_Elite_Roster_Base_Male"));
	PreviewModel = FSoftObjectPath(TEXT("/Game/GameData/Resources/Models/WrestlerData/Elite_Roster_Base_Male/SK_Elite_Roster_Base_Male.SK_Elite_Roster_Base_Male"));
	PreviewOpponent = PreviewModel;
	OutputFolder.Path = TEXT("/Game/GameData/Resources/Animations/Ingame");
}
