// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AnimGenEditor : ModuleRules
{
	public AnimGenEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(
			new string[] {
				// ... add public include paths required here ...
			}
			);
				
		
		PrivateIncludePaths.AddRange(
			new string[] {
				// ... add other private include paths required here ...
			}
			);
			
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"AnimDatabase",
				"AnimDatabaseEditor",
				"AnimGen",
				"Learning",
				"LearningTraining",
				"AnimGraph",
				// ... add other public dependencies that you statically link with here ...
			}
			);
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
				"InputCore",
				"EditorFramework",
				"UnrealEd",
				"LevelEditor",
				"DetailCustomizations",
				"EditorStyle",
				"EditorViewport",
				"Projects",
				"AssetDefinition",
				"EditorWidgets",
				"PropertyEditor",
				"KismetWidgets",
				"SequencerWidgets",
				"ToolWidgets",
				"AdvancedPreviewScene",
				"GraphEditor",
				"ClassViewer",
				"RenderCore",
				"BlueprintGraph",
				"Learning",
				"LearningTraining",
				"Json",
				"JsonUtilities",
				"NNE",
				"NNERuntimeBasicCpu",
				"Blutility",
				"DrawDebugLibrary",
				"PythonScriptPlugin",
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
