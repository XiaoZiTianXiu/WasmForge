// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AIAssistantEditor : ModuleRules
{
	public AIAssistantEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		IWYUSupport = IWYUSupport.Full;
		bUseUnity = true;

		PublicDefinitions.Add("WITH_AIASSISTANT_EPIC_INTERNAL=1");

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"AIAssistant",
				"AsyncFunctionResult",
				"Core",
				"CoreUObject",
				"ToolsetRegistry",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ApplicationCore",
				"AssetRegistry",
				"AsyncFunctionResultEditor",
				"BlueprintGraph",
				"ContentBrowser",
				"ContentBrowserData",
				"DeveloperSettings",
				"EditorFramework",
				"EditorScriptingUtilities",
				"EditorSubsystem",
				"Engine",
				"FileSandboxCore",
				"GraphEditor",
				"HTTP",
				"InputCore",
				"Json",
				"JsonUtilities",
				"JsonUtilitiesEditor",
				"Kismet",
				"LevelEditor",
				"MaterialEditor",
				"ModelContextProtocol",
				"Projects",
				"PropertyEditor",
				"PythonScriptPlugin",
				"Slate",
				"SlateCore",
				"StatusBar",
				"ToolMenus",
				"ToolsetRegistryEditor",
				"UMG",
				"UMGEditor",
				"UnrealEd",
			}
		);

		PrivateIncludePathModuleNames.Add("MainFrame");
	}
}
