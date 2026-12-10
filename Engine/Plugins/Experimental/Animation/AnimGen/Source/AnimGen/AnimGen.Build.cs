// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AnimGen : ModuleRules
{
	public AnimGen(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(
			new string[] {
				// ... add public include paths required here ...
			}
			);
				
		
		PrivateIncludePaths.AddRange(
			new string[] {
				// ... add other private include paths required here ...
			}
			);
			
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"Learning",
				"AnimDatabase",
				"UAF",
				"UAFAnimGraph",
				"UAFPoseSearch",
				"Engine",
				// ... add other public dependencies that you statically link with here ...
			}
			);
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"InputCore",
				"NetCore",
				"CoreUObject",
				"Slate",
				"SlateCore",
				"Json",
				"Projects",
				"NNE",
				"NNERuntimeBasicCpu",
				"DrawDebugLibrary",
				"RigVM",
				"PoseSearch"
				// ... add private dependencies that you statically link with here ...	
			}
			);
		
		
		if (Target.bBuildEditor)
		{
			// Public because the editor-only trainers expose training subprocess, shared memory and notification types in their headers
			PublicDependencyModuleNames.AddRange(new string[] { "LearningTraining", "Slate" });
		}

		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				// ... add any modules that your module loads dynamically here ...
			}
			);
	}
}
