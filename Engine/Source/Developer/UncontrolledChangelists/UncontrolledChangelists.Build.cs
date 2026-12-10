// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class UncontrolledChangelists : ModuleRules
{
	public UncontrolledChangelists(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"SlateCore",
				"InputCore",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Json",
				"SourceControl",
				"AssetRegistry",
			}
		);

		if (Target.bBuildEditor)
        {
			PrivateDependencyModuleNames.AddRange(
                new string[]
				{
					"EditorFramework",
					"Engine",
					"PackagesDialog",
				}
			);
        }
	}
}
