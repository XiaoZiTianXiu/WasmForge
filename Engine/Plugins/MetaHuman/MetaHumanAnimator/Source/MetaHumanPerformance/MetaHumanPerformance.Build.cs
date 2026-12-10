// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MetaHumanPerformance : ModuleRules
{
	public MetaHumanPerformance(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"Engine",
			"MetaHumanCaptureData",
			"MetaHumanPipelineCore",
			"MetaHumanPipeline",
			"MetaHumanCoreTech",
			"MetaHumanCoreTechLib",
			"MetaHumanBodyTrackerInterface",
		});

		if (Target.bBuildEditor == true)
		{
			PublicDependencyModuleNames.AddRange(new string[]
			{
				"MetaHumanCoreEditor",
				"CaptureDataEditor"
			});
			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"UnrealEd",
				"ToolWidgets",
			});
		}

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CoreUObject",
			"Slate",
			"SlateCore",
			"InputCore",
			"EditorFramework",
			"EditorViewport",
			"MovieSceneTools",
			"MediaCompositing",
			"MediaCompositingEditor",
			"CinematicCamera",
			"MediaAssets",
			"AnimationCore",
			"Sequencer",
			"LevelSequence",
			"LevelSequenceEditor",
			"MovieScene",
			"MovieSceneTracks",
			"ImgMedia",
			"ToolMenus",
			"ControlRig",
			"ControlRigDeveloper",
			"ControlRigEditor",
			"RigLogicModule",
			"RigVM",
			"RigVMDeveloper",
			"Projects",
			"PropertyEditor",
			"NNE",
			"InteractiveToolsFramework",
			"EditorInteractiveToolsFramework",
			"AdvancedPreviewScene",
			"AssetDefinition",
			"CameraCalibrationCore",
			"LensComponent",
			"ContentBrowserData",
			"IKRig",
			"PerformanceCaptureCore",
			"MetaHumanCore",
			"MetaHumanCoreEditor",
			"MetaHumanImageViewer",
			"MetaHumanImageViewerEditor",
			"MetaHumanIdentity",
			"MetaHumanIdentityEditor",
			"MetaHumanSequencer",
			"MetaHumanToolkit",
			"MetaHumanFaceContourTracker",
			"MetaHumanFaceAnimationSolver",
			"MetaHumanCaptureDataEditor",
			"MetaHumanPlatform",
			"MetaHumanSDKRuntime",
			"CaptureDataCore",
			"MetaHumanCaptureUtils",
			"CaptureDataUtils",
			"AudioPlatformConfiguration",
			"MetaHumanSpeech2Face",
			"SpeechAnimationSolver",
			"MetaHumanBodyTrackerInterface",
			"EditorScriptingUtilities",
			"OutputLog"
		});
	}
}