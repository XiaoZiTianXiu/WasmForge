// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class Mover : ModuleRules
{
	public Mover(ReadOnlyTargetRules Target) : base(Target)
	{

		// TODO: find a better way to manage optional dependencies, such as Water and PoseSearch. This includes module dependencies here, as well as .uplugin dependencies.

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"NetCore",
				"InputCore",
				"NetworkPrediction",
				"AnimGraphRuntime",
				"MotionWarping",
				"Water",
				"GameplayTags",
				"NavigationSystem"
			}
			);
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Chaos",
				"CoreUObject",
				"Engine",
				"PhysicsCore",
				"DeveloperSettings",
				"PoseSearch"
			}
			);

		if (IsChaosVisualDebuggerSupported(Target))
		{
			PublicDependencyModuleNames.Add("MoverCVDData");
		}
		SetupModuleChaosVisualDebuggerSupport(Target);

		SetupGameplayDebuggerSupport(Target);

		SetupModulePhysicsSupport(Target);
	}
}
