using UnrealBuildTool;

public class AEWAnimImporter : ModuleRules
{
	public AEWAnimImporter(ReadOnlyTargetRules Target) : base(Target)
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
			"RenderCore",
			"RHI",
			"ToolMenus",
			"PropertyEditor",
			"AssetRegistry",
			"AssetTools",
			"ContentBrowser",
			"DesktopPlatform",
			"Json",
			"Projects",
			"Settings",
			"AEWModdingCore"
		});
	}
}
