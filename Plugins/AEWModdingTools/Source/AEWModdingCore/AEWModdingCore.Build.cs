using UnrealBuildTool;

public class AEWModdingCore : ModuleRules
{
	public AEWModdingCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "DeveloperSettings", "Slate", "SlateCore", "InputCore", "ToolMenus", "UnrealEd" });
		PrivateDependencyModuleNames.AddRange(new string[] { "RenderCore", "RHI", "EditorStyle", "PropertyEditor", "Settings", "AssetTools", "AssetRegistry", "ContentBrowser", "FileUtilities", "DesktopPlatform", "UATHelper", "DerivedDataCache", "Json", "Projects" });
	}
}
