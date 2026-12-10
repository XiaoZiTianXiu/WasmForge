// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
    public class OpenXRHandTracking: ModuleRules
    {
        public OpenXRHandTracking(ReadOnlyTargetRules Target) 
				: base(Target)
        {
			PublicDependencyModuleNames.Add("InputDevice");

            PrivateDependencyModuleNames.AddRange(
                new string[]
                {
                    "Core",
                    "CoreUObject",
                    "Engine",
					"HeadMountedDisplay",
					"XRBase",
                    "InputCore",
					"LiveLinkAnimationCore",
					"LiveLinkInterface",
					"OpenXRHMD",
					"OpenXRInput",
					"Slate",
					"SlateCore",
					"ApplicationCore"
				}
				);

            AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenXR");

            if (Target.bBuildEditor == true)
            {
				PrivateDependencyModuleNames.Add("EditorFramework");
				PrivateDependencyModuleNames.Add("UnrealEd");
				PrivateDependencyModuleNames.Add("InputEditor");
            }
        }
    }
}
