// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class GaussianSplatShader : ModuleRules
{
    public GaussianSplatShader(ReadOnlyTargetRules Target) : base(Target)
    {
		PublicIncludePaths.Add(Path.Combine(ModuleDirectory, "../../Shaders/Shared"));

		PrivateDependencyModuleNames.AddRange(
            new string[] {
                "CoreUObject",
                "Engine",
                "Renderer",
            }
        );

        PublicDependencyModuleNames.AddRange(
            new string[] {
                "Core",
                "RenderCore",
                "RHI",
                "Projects",
            }
        );
    }
}
