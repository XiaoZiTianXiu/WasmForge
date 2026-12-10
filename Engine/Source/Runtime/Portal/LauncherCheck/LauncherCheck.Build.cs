// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class LauncherCheck : ModuleRules
{
	public LauncherCheck(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"HTTP",
			}
		);

		if (Target.bUseLauncherChecks)
		{
			PublicDefinitions.Add("WITH_LAUNCHERCHECK=1");
			PublicDependencyModuleNames.Add("LauncherPlatform");
		}
        else
        {
            PublicDefinitions.Add("WITH_LAUNCHERCHECK=0");
        }
    }
}
