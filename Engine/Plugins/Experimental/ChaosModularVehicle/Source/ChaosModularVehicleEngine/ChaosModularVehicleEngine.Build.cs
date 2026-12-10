// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class ChaosModularVehicleEngine : ModuleRules
	{
		public ChaosModularVehicleEngine(ReadOnlyTargetRules Target) : base(Target)
		{
			SetupModulePhysicsSupport(Target);

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Chaos",
					"Engine",
					"RenderCore",
					"RHI",
					"EnhancedInput",
					"AnimGraphRuntime",
					"Renderer",
					"ChaosVehiclesCore",
					"ChaosModularVehicle",
					"NetCore",
					"GeometryCollectionEngine",
					"ChaosSolverEngine"
				}
			);

			PrivateDefinitions.Add("CHAOS_INCLUDE_LEVEL_1=1");
			SetupIrisSupport(Target);
		}
	}
}
