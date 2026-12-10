// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;
using System.IO;

namespace UnrealBuildTool.Rules
{
    public class PixelStreaming2Core : ModuleRules
    {
        public PixelStreaming2Core(ReadOnlyTargetRules Target) : base(Target)
        {
            PublicDependencyModuleNames.AddRange(new string[] { 
                "CoreUObject",
                "PixelCapture",
                "RHI",
                "WebRTC"
            });

            PrivateDependencyModuleNames.AddRange(new string[]
            {
                "Core"
            });
        }
    }
}
