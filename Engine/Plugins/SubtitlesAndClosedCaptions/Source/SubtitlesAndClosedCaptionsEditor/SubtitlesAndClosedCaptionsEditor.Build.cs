// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class SubtitlesAndClosedCaptionsEditor : ModuleRules
	{
		public SubtitlesAndClosedCaptionsEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

			PrivateDependencyModuleNames.AddRange
			(
				new string[]
				{
					"AssetRegistry",
					"AssetTools",
					"Blutility",
					"DataValidation",
					"LevelSequence",
					"MovieScene",
					"MovieSceneTools",
					"Overlay",
					"Sequencer",
					"SequencerCore",
					"Slate",
					"SlateCore",
					"SubtitlesAndClosedCaptions",
				}
			);

			PublicDependencyModuleNames.AddRange
			(
				new string[]
				{
					"AssetDefinition",
					"Core",
					"CoreUObject",
					"Engine",
					"UnrealEd"
				}
			);
		}
	}
}
