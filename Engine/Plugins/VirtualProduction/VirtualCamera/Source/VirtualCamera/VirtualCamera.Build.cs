// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class VirtualCamera : ModuleRules
{
	public VirtualCamera(ReadOnlyTargetRules Target) : base(Target)
	{
		DefaultBuildSettings = BuildSettingsVersion.Latest;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"AugmentedReality",
				"CinematicCamera",
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"LevelSequence",
				"LiveLinkInterface",
				"MovieScene",
				"RemoteSession",
				"TimeManagement",
				"UMG",
				"VCamCore",
				"VPUtilities",
				"AssetRegistry",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"MediaIOCore",
				"Slate",
				"AdvancedWidgets",
				"MovieSceneTracks",
				"AnimationCore",  // FTransformFilter, FFilterOptionPerAxis - ClearVCamConstraintBakeTracks
				"Constraints",    // UTickableParentConstraint, FConstraintAndActiveChannel
			}
		);
		
		if (Target.bBuildEditor == true)
		{
			PublicDependencyModuleNames.AddRange(new string[]
			{
				"LevelSequenceEditor",
				"Sequencer",
				"SlateCore",
				"TakeRecorder"
			});
			
			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"ConcertTakeRecorder",
				"EditorFramework",
				"EditorScriptingUtilities",
				"LevelEditor",
				"TakesCore",
				"TakeRecorderSources",
				"UnrealEd",
				"VPUtilitiesEditor",
			});
		}
	}
}
