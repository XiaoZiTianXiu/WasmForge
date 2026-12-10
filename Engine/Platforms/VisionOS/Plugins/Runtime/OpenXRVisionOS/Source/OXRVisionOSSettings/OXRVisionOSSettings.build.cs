// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatforms("VisionOS", "Win64", "Mac")]
public class OXRVisionOSSettings : ModuleRules
{
	public OXRVisionOSSettings(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
                "Core",
                "CoreUObject",
                "Engine",
			}
		);

		PublicDependencyModuleNames.Add("DeveloperSettings");

		// Needed to include ISettingsModule.h
		PrivateIncludePathModuleNames.Add("Settings");
	}
}
