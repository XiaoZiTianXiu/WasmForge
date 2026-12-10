// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatformGroups("Windows")]
public class MSGameStorePlatformFeatures : ModuleRules
{
	public MSGameStorePlatformFeatures( ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(new string[]
			{
				"Core",
				"Engine",
				"GRDK",
			});

		PublicDependencyModuleNames.AddRange(new string[]
			{
				"WindowsPlatformFeatures",
			});
	}
}
