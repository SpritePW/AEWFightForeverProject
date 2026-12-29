#include "AnimImporterSettings.h"

UAnimImporterSettings::UAnimImporterSettings()
{
	Skeleton = FSoftObjectPath(TEXT("/Game/GameData/Resources/Models/WrestlerData/Elite_Roster_Base_Male/SKEL_Elite_Roster_Base_Male.SKEL_Elite_Roster_Base_Male"));
	OutputFolder.Path = TEXT("/Game/GameData/Resources/Animations/Ingame");
}
