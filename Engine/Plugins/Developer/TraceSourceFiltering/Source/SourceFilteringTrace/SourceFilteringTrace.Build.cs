// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class SourceFilteringTrace : ModuleRules
{
	public SourceFilteringTrace(ReadOnlyTargetRules Target) : base(Target)
	{
        PrivateDependencyModuleNames.AddRange(
                new string[] {
                    "Core",
					"CoreUObject",
                    "TraceLog",
                    "Engine",
                    "SourceFilteringCore",
					"PropertyPath",
					"AssetRegistry",
					"DeveloperSettings"
				}
            );

        if (Target.Type == TargetType.Editor)
        {
            PrivateDependencyModuleNames.AddRange(
				new string[] {
					"UnrealEd"
				}
			);
        }
    }
}
