// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules;

[SupportedPlatforms(UnrealPlatformClass.Desktop)]
public class HordeTest : ModuleRules
{
	public HordeTest(ReadOnlyTargetRules target) : base(target)
	{
		PrivateDependencyModuleNames.AddRange([
			"Core",
			"Horde",
			"DesktopPlatform",
			"HTTP"
		]);
	}
}