// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System;

public class SpatializationEditor : ModuleRules
{
	public SpatializationEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
                "AudioEditor"
            }
			);
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetDefinition",
				"CoreUObject",
				"EditorFramework",
				"Engine",
				"AudioMixer",
                "LevelEditor",
				"Spatialization",
				"UnrealEd"
            }
			);

        PrivateIncludePathModuleNames.Add("TargetPlatform");
    }
}
