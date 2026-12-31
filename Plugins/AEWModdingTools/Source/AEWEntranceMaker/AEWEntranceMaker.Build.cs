using UnrealBuildTool;

public class AEWEntranceMaker : ModuleRules
{
	public AEWEntranceMaker(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "DeveloperSettings" });

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate",
			"SlateCore",
			"InputCore",
			"EditorStyle",
			"UnrealEd",
			"ToolMenus",
			"PropertyEditor",
			"AssetRegistry",
			"AssetTools",
			"DesktopPlatform",
			"Json",
			"LevelSequence",
			"MovieScene",
			"MovieSceneTracks",
			"MovieSceneTools",
			"Sequencer",
			"CinematicCamera",
			"BlueprintGraph",
			"RenderCore",
			"RHI",
			"Settings",
			"AEWModdingCore"
		});
	}
}
