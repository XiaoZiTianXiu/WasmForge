// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MarkingMenusSequencer : ModuleRules
{
	public MarkingMenusSequencer(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"Slate",
				"SlateCore",
				"ToolMenus",
				"MarkingMenus",
				"MarkingMenusLevelEditor", // Adds the level editor Sequencer's commands to level viewport menus.
				"Sequencer",
				"MovieScene",
				"SequencerCore", // CastDynamic, to reach the Curve Editor extension of a sequencer's view model
				"CurveEditor", // The Curve Editor panel that menus match and take commands from
				"UnrealEd", // MVVM/ViewModels/SequencerEditorViewModel.h includes Toolkits/AssetEditorToolkit.h
				"ToolWidgets", // ISequencer.h includes Filters/SBasicFilterBar.h, which Sequencer exposes only privately
				"TweeningUtilsEditor", // The Blend Sliders menu's commands
				"LevelSequence", // Tests only: hosts a real sequencer.
				"MovieSceneTracks", // Tests only: adds a camera cut track
			}
		);
	}
}
