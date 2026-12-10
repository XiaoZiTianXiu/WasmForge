// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class CinematicPrestreamingEditor : ModuleRules
{
	public CinematicPrestreamingEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		ShortName = "CinePrestreamEd";

		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CinematicPrestreaming",
				"LevelSequence",
				"MovieRenderPipelineCore",
				"MovieRenderPipelineRenderPasses",
				"MovieRenderPipelineEditor",
				"MovieScene",
				"SequencerCore",
				"Sequencer",
				"UnrealEd",
				"EditorSubsystem"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"RenderCore",
				"Slate",
				"SlateCore",
			}
		);
	}
}
