// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatforms("IOS", "TVOS", "VisionOS")]
public class BackgroundHttpIOS : ModuleRules
{
    public BackgroundHttpIOS(ReadOnlyTargetRules Target) : base(Target)
    {
		bRequiresPlatformSDK = true;

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
				"BackgroundHTTPFileHash"
            }
        );

		PublicIncludePathModuleNames.AddRange(
            new string[] {
                "BackgroundHTTP",
            }
        );

		PrivateDependencyModuleNames.Add("BuildSettings");
    }
}
