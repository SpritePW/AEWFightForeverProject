#include "AEWModdingSettings.h"

UAEWModdingSettings::UAEWModdingSettings()
{
	DataTablesLabel = TEXT("/Game/GameData/Assets/DataTable/PAL_DataTables");
	EssentialLabels.Add(FSoftObjectPath(TEXT("/Game/GameData/Levels/RingType/Octagon/PAL_RingTypeOctagon.PAL_RingTypeOctagon")));
	FDirectoryPath Tables;
	Tables.Path = TEXT("/Game/GameData/Assets/DataTable");
	TableFolders.Add(Tables);
}
