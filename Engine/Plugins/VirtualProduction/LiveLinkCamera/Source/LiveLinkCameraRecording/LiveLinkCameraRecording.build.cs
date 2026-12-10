// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class LiveLinkCameraRecording : ModuleRules
{
	public LiveLinkCameraRecording(ReadOnlyTargetRules Target) : base(Target)
	{		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CameraCalibrationCore",
				"CinematicCamera",
				"Core",
				"CoreUObject",
				"Engine",
				"LevelSequence",
				"LiveLinkCamera",
				"LiveLinkComponents",
				"LiveLinkInterface",
				"LiveLinkMovieScene",
				"LiveLinkSequencer",
				"MovieScene",
				"MovieSceneTools",
				"MovieSceneTracks",
				"Sequencer",
				"Slate",
				"SlateCore",
				"UnrealEd",
				"TakeTrackRecorders",
			}
		);
	}
}
