// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
    public class AugmentedReality : ModuleRules
    {
        public AugmentedReality(ReadOnlyTargetRules Target) : base(Target)
        {
            PrivateDependencyModuleNames.AddRange(
                new string[]
                {
                    "Core",
                    "CoreUObject",
                    "Engine",
                    "EngineSettings",
                    "RenderCore",
                    "RHI"
                }
           );
		   
		   if (Target.bBuildEditor)
		   {
			  PrivateDependencyModuleNames.Add("UnrealEd");
		   }

            PublicDependencyModuleNames.AddRange(
                new string[]
                {
                    "MRMesh"
                }
            );

            PublicIncludePathModuleNames.AddRange(
                new string[]
                {
                    "HeadMountedDisplay",
                }
           );

        }
    }
}
