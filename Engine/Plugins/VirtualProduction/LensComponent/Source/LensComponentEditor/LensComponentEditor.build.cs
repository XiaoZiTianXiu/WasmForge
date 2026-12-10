// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class LensComponentEditor : ModuleRules
	{
		public LensComponentEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"CameraCalibrationCore",
					"CameraCalibrationCoreEditor",
					"Core",
					"CoreUObject",
					"Engine",
					"LensComponent",
					"LevelSequence",
					"MovieScene",
					"MovieSceneTools",
					"Sequencer",
					"Slate",
					"SlateCore",
					"TakeTrackRecorders",
					"UnrealEd",
				}
			);
		}
	}
}
