// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
    public class WebBrowserNativeProxy : ModuleRules
    {
        public WebBrowserNativeProxy(ReadOnlyTargetRules Target) : base(Target)
        {
            PublicDependencyModuleNames.AddRange(
                new string[]
                {
                    "Core",
                    "CoreUObject",
                    "WebBrowser"
                }
            );

            PrivateDependencyModuleNames.AddRange(
            new string[]
                {
                    "SlateCore",
                    "Slate",
                }
            );
        }
    }
}