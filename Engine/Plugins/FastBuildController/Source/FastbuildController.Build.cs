// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class FastBuildController : ModuleRules
{
	public FastBuildController(ReadOnlyTargetRules TargetRules)
		: base(TargetRules)
	{
		bRequiresPlatformSDK = true;
		
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"RenderCore"
		});

		PrivateIncludePathModuleNames.AddRange(
			new string[] {
				"DistributedBuildInterface",
				"TargetPlatform"
			}
		);
	}
}
