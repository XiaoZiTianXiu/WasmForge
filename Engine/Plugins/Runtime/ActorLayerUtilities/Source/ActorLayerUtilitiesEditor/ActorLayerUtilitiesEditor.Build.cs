// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ActorLayerUtilitiesEditor : ModuleRules
{
	public ActorLayerUtilitiesEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ActorLayerUtilities",
				"Core",
				"CoreUObject",
				"EditorWidgets",
				"Engine",
				"Layers",
				"LevelEditor",
				"PropertyEditor",
				"SlateCore",
				"Slate",
				"UnrealEd",
				"EditorStyle",
			}
		);
	}
}
