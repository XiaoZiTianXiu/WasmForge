// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MovieRenderPipelineEditor : ModuleRules
{
	public MovieRenderPipelineEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicIncludePaths.AddRange(
			new string[] {
            }
		);
		 
		PrivateIncludePaths.AddRange(
			new string[] {
            }
        );

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"TimeManagement",
				"MovieScene",
                "MovieSceneTools",
                "MovieSceneTracks",
				"MovieRenderPipelineCore",
                "MovieRenderPipelineRenderPasses",
                "MovieRenderPipelineSettings",
				"Settings",
				"ContentBrowser",
				"PropertyEditor",
				"EditorWidgets",
				"EditorSubsystem",
				"FunctionalTesting",
            }
        );

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetDefinition",
				"ControlRig",	// Required for ControlRig manipulation done in Quick Render
				"CoreUObject",
				"Engine",
				"Kismet",
				"Slate",
				"SlateCore",
				"InputCore",
				"MovieSceneCaptureDialog",
                "MovieSceneCapture",
                "LevelSequence",
				"EditorFramework",
                "UnrealEd",
                "WorkspaceMenuStructure",				
				"LevelSequenceEditor",
				"DeveloperSettings",
				"MessageLog",
				"Sequencer",
				"ToolMenus",
				"EditorStyle",
				"Json",
				"JsonUtilities",
				"ScreenShotComparisonTools",
				"AutomationMessages",
				"ToolWidgets",
				"ConsoleVariablesEditor",
				"GraphEditor",
				"StructUtilsEditor",
				"ApplicationCore",
				"KismetWidgets",
				"BlueprintGraph",
				"OpenColorIO",
				"OpenColorIOEditor",
				"Imath",		// This and UEOpenExr are only required for use of UMovieGraphImageSequenceOutputNode. Ideally these are refactored
				"UEOpenExr",	// out of the ImageSequenceOutputNode header at some point so these dependencies can be removed.
				"Projects",		// For IPluginManager
				"NamingTokensUI",
				"CinematicCamera",
				"RenderCore",
				"RHI",
			}
        );

		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				
			}
		);
    }
}
