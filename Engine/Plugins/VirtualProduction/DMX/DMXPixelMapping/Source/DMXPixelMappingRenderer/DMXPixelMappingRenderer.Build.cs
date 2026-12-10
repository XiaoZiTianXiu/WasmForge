// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class DMXPixelMappingRenderer : ModuleRules
{
    public DMXPixelMappingRenderer(ReadOnlyTargetRules Target) : base(Target)
    {
        PrivateDependencyModuleNames.AddRange(
            new string[] {
                "Core",
                "Engine",
                "CoreUObject",
				"Projects",
				"RenderCore",
				"RHI",
				"Slate",
				"SlateCore",
				"UMG",
                "DMXRuntime"
			}
        );


        PublicDependencyModuleNames.AddRange(
            new string[] {
                "Core",
				"CoreUObject",
			}
		);
    }
}
