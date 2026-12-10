// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class BackgroundHTTP : ModuleRules
{
    public BackgroundHTTP(ReadOnlyTargetRules Target) : base(Target)
    {
		bRequiresPlatformSDK = true;


        PublicIncludePathModuleNames.AddRange(
            new string[] {
                "HTTP",
            }
        );

        PublicDependencyModuleNames.AddRange(
            new string[]
            {
                "Core",
                "CoreUObject",
                "ApplicationCore",
                "Engine",
                "HTTP",
                "BackgroundHTTPFileHash"
            }
        );

 		if (Target.IsInPlatformGroup(UnrealPlatformGroup.IOS))
		{
			PublicDependencyModuleNames.Add("BackgroundHttpIOS");
		}
    }
}
