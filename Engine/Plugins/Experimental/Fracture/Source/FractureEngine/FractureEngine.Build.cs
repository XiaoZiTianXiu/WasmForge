// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class FractureEngine : ModuleRules
	{
		public FractureEngine(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"DataflowCore",
					"PlanarCut",
					"GeometryCore",
					"DynamicMesh",
					"Voronoi",
					"MeshUtilitiesCommon", // for FDisjointSet
				}
				);
			SetupModulePhysicsSupport(Target);
		}
	}
}

