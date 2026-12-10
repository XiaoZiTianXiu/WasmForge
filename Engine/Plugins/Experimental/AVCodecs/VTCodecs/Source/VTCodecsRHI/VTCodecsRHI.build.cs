// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;
using System;

public class VTCodecsRHI : ModuleRules
{
    public VTCodecsRHI(ReadOnlyTargetRules Target) : base(Target)
    {
		bRequiresPlatformSDK = true;
        bLegacyPublicIncludePaths = false;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
        
        PrivateDependencyModuleNames.AddRange(new string[] {
            "Core",
            "Engine",
            "AVCodecsCore",
            "RHI",
            "VTCodecs"
        });

        PublicDependencyModuleNames.AddRange(new string[] {
            "RenderCore",
            "Core",
            "CoreUObject",
        });
        
        PublicFrameworks.AddRange(new string[]{
            "AVFoundation",
            "VideoToolbox"
        });
    }
}
