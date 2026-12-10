// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ModelingEditorUI : ModuleRules
{
	public ModelingEditorUI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				// ... add other public dependencies that you statically link with here ...
			}
            );
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
                "CoreUObject",
                "ApplicationCore",
				"AppFramework",
                "Slate",
                "SlateCore",
                "Engine",
                "InputCore",
				"EditorFramework",
				"UnrealEd",
                "ContentBrowser",
				"ContentBrowserData",
				"InteractiveToolsFramework",
                "LevelEditor",
				"ModelingComponents", // FTransformGizmoDataBinder
				"StatusBar",
                "Projects",
				"ToolWidgets",
				"EditorWidgets",
				"DeveloperSettings",
				"Persona",
				"ModelingUI",
				"MeshModelingToolsEditorOnlyExp",
				"MeshModelingTools",
			}
			);


		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				// ... add any modules that your module loads dynamically here ...
			}
			);
	}
}
