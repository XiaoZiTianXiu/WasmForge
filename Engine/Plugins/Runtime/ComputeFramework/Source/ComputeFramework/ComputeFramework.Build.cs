// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
    public class ComputeFramework : ModuleRules
    {
        public ComputeFramework(ReadOnlyTargetRules Target) : base(Target)
        {
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"RHI", // We include RHIDefinitions.h in a public header, which is required for the symbol HAS_GPU_STATS
				}
			);

            PrivateDependencyModuleNames.AddRange(
                new string[]
                {
                    "Core",
					"CoreUObject",
					"Engine",
					"Projects",
					"RenderCore",
					"Renderer",
				}
			);

			PrivateIncludePathModuleNames.AddRange(
				new string[]
				{
					"DerivedDataCache",
				}
			);

			if (Target.bBuildWithEditorOnlyData)
			{
				PrivateDependencyModuleNames.Add("DerivedDataCache");
			}
		}
	}
}
