// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class PCG : ModuleRules
	{
		public PCG(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"ComputeFramework",
					"Core",
					"CoreUObject",
					"DeveloperSettings",
					"Engine",
					"Foliage",
					"GeometryAlgorithms",
					"GeometryCore",
					"GeometryFramework",
					"Landscape",
					"PhysicsCore",
					"Projects",
					"RenderCore",
					"RHI",
				});
			SetupModulePhysicsSupport(Target);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"NavigationSystem",
					"PCGCompute",
					"Renderer",
					"Voronoi",
					"Json"
				});

			if (Target.bBuildEditor == true)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"UnrealEd",
						"Settings",
						"SourceControl",
						"InteractiveToolsFramework",
						"DataHierarchyEditor"
					});
			}

			//PublicDefinitions.Add("PCG_DATA_USAGE_LOGGING"); // Generates log to help debug lifetimes of transient resources.
			//PublicDefinitions.Add("PCG_GPU_KERNEL_PROFILING"); // Enables repeating kernel dispatches every frame to help profiling.
		}
	}
}
