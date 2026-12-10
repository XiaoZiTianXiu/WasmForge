// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class CurveEditorTools : ModuleRules
{
	public CurveEditorTools(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CurveEditor",
				"Engine",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"InputCore",
				"SlateCore",
				"Slate",
				"SequencerWidgets",
				"EditorFramework",
				"UnrealEd",
				"CoreUObject",
				"AudioMixer",
				"SignalProcessing",
				"EditorStyle", 
				"TweeningUtils",
				"TweeningUtilsEditor",
			}
		);
	}
}