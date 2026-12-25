using UnrealBuildTool;

public class AEWArenaMaker : ModuleRules
{
	public AEWArenaMaker(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "DeveloperSettings" });
		PrivateDependencyModuleNames.AddRange(new string[] {
			"UnrealEd", "AssetTools", "AssetRegistry", "Slate", "SlateCore", "InputCore", "EditorStyle", "PropertyEditor", "ToolMenus", "Settings", "AEWModdingCore", "BlueprintGraph", "MeshDescription", "StaticMeshDescription"
		});
	}
}
