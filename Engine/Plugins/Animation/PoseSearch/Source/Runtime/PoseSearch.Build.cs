// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class PoseSearch : ModuleRules
{
	public PoseSearch(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		AddEngineThirdPartyPrivateStaticDependencies(Target,
			"Eigen",
			"nanoflann"
		);

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"AnimationCore",
				"AnimGraphRuntime",
				"BlendStack",
				"Chooser",
				"Core",
				"CoreUObject",
				"Engine",
				"TraceLog"
			}
		);

		PrivateDependencyModuleNames.AddRange(
		new string[]{
			"AnimationWarpingRuntime",
			"DeveloperSettings",
			"GameplayTags",
			"MotionWarping",
			"RewindDebuggerRuntimeInterface"
		}
		);

		if (Target.bCompileAgainstEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"AnimationModifiers",
					"AnimationBlueprintLibrary",
					"DerivedDataCache",
					"RigVM",
					"RigVMDeveloper",
					"UnrealEd"
				}
			);
		}
	}
}
