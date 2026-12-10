// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class WaveTableEditor : ModuleRules
{
	public WaveTableEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"AssetTools",
			"SlateCore",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"AssetDefinition",
			"AudioEditor",
			"AudioExtensions",
			"Core",
			"CoreUObject",
			"CurveEditor",
			"Engine",
			"EditorFramework",
			"EditorWidgets",
			"GameProjectGeneration",
			"InputCore",
			"PropertyEditor",
			"SequenceRecorder",
			"Slate",
			"ToolWidgets",
			"UnrealEd",
			"WaveTable",
		});
	}
}
