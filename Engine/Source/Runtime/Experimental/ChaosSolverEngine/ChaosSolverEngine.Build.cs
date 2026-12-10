// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class ChaosSolverEngine : ModuleRules
	{
		public ChaosSolverEngine(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"RenderCore",
					"RHI",
					"DeveloperSettings",
					"DataflowCore",
					"DataflowEngine",
					"DataflowSimulation",
					"ChaosVDRuntime", // If CVD is compiled out, this only provides access to its structs data types
					"TraceBasedDebuggers"
				}
				);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Messaging",
					"RigidPhysics",
				}
				);

			SetupModulePhysicsSupport(Target);
			SetupModuleChaosVisualDebuggerSupport(Target);
			PrivateDefinitions.Add("CHAOS_INCLUDE_LEVEL_1=1");

			bAllowUETypesInNamespaces = true;
		}
	}
}
