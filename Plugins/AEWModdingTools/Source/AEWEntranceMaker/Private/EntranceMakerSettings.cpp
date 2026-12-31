#include "EntranceMakerSettings.h"

UEntranceMakerSettings::UEntranceMakerSettings()
{
	Skeleton = FSoftObjectPath(TEXT("/Game/GameData/Resources/Models/WrestlerData/Elite_Roster_Base_Male/SKEL_Elite_Roster_Base_Male.SKEL_Elite_Roster_Base_Male"));
	PreviewModel = FSoftObjectPath(TEXT("/Game/GameData/Resources/Models/WrestlerData/Elite_Roster_Base_Male/SK_Elite_Roster_Base_Male.SK_Elite_Roster_Base_Male"));
	EntranceFolder.Path = TEXT("/Game/GameData/Resources/Animations/Cutsene/Entranse");
	EntranceTable = FSoftObjectPath(TEXT("/Game/GameData/Assets/DataTable/Cutscene/New/DT_ELEntranceCutsceneAnimationData_New.DT_ELEntranceCutsceneAnimationData_New"));
	BaseEntranceTable = FSoftObjectPath(TEXT("/Game/GameData/Assets/DataTable/Cutscene/DT_ELEntranceCutsceneAnimationData.DT_ELEntranceCutsceneAnimationData"));
	UnlockTable = FSoftObjectPath(TEXT("/Game/GameData/Assets/DataTable/Unlockable/New/DT_UnlockableItemParam_EntranceMotion.DT_UnlockableItemParam_EntranceMotion"));
	BaseUnlockTable = FSoftObjectPath(TEXT("/Game/GameData/Assets/DataTable/Unlockable/DT_UnlockableItemParam.DT_UnlockableItemParam"));
	VictoryFolder.Path = TEXT("/Game/GameData/Resources/Animations/Cutsene/Victory");
	VictoryTable = FSoftObjectPath(TEXT("/Game/GameData/Assets/DataTable/Cutscene/New/DT_ELVictoryCutsceneAnimationData_New.DT_ELVictoryCutsceneAnimationData_New"));
	BaseVictoryTable = FSoftObjectPath(TEXT("/Game/GameData/Assets/DataTable/Cutscene/DT_ELVictoryCutsceneAnimationData.DT_ELVictoryCutsceneAnimationData"));
	UnlockTemplateRow = TEXT("Item7000001");
}
