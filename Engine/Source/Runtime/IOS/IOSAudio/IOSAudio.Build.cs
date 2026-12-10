// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class IOSAudio : ModuleRules
{
	public IOSAudio(ReadOnlyTargetRules Target) : base(Target)
	{
		bRequiresPlatformSDK = true;

		BinariesSubFolder = "IOS";

		PrivateIncludePathModuleNames.Add("TargetPlatform");

		PublicIncludePaths.AddRange(new string[]
		{
		});
		
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
            "AudioMixer"
		});

		PublicFrameworks.AddRange(new string[]
		{
			"AudioToolbox",
			"CoreAudio",
			"AVFoundation"
		});
	}
}
