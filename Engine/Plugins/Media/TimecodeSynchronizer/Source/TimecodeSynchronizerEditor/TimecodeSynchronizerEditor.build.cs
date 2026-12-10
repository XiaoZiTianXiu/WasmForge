// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TimecodeSynchronizerEditor : ModuleRules
{
	public TimecodeSynchronizerEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"AssetTools",
				"Core",
				"CoreUObject",
				"EditorFramework",
				"Engine",		
				"InputCore",
                "MediaAssets",
                "MediaPlayerEditor",
                "PropertyEditor",
                "SlateCore",
				"Slate",
                "TimecodeSynchronizer",
                "UnrealEd",
			});
	}
}
