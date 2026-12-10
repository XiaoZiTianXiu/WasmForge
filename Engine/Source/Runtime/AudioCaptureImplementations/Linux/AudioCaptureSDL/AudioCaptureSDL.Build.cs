// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AudioCaptureSDL : ModuleRules
{
	public AudioCaptureSDL(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"AudioCaptureCore"
			}
		);

		if (Target.IsInPlatformGroup(UnrealPlatformGroup.Linux) && Target.Type != TargetType.Server)
		{
			PrivateDependencyModuleNames.Add("ApplicationCore");
			AddEngineThirdPartyPrivateStaticDependencies(Target, "SDL3");
			PublicDefinitions.Add("WITH_AUDIOCAPTURE_SDL=1");
			PublicDefinitions.Add("WITH_AUDIOCAPTURE=1");
		}
		else
		{
			PublicDefinitions.Add("WITH_AUDIOCAPTURE_SDL=0");
		}
	}
}
