// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class HairStrandsDataflow: ModuleRules
	{
		public HairStrandsDataflow(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"ChaosCore",
					"Chaos",
					"DataflowCore",
					"DataflowEngine",
					"DataflowEditor",
					"DataflowNodes",
					"DataflowEnginePlugin",
					"HairStrandsCore",
					"Engine",
					"GeometryAlgorithms",
					"GeometryCore",
					"MeshConversion",
					"MeshConversionEngineTypes",
					"MeshDescription",
					"DynamicMesh",
					"SkeletalMeshDescription",
					"SkeletalMeshUtilitiesCommon",
					"StaticMeshDescription",
					"Slate",
					"SlateCore",
					"UnrealEd"
				}
			);
		}
	}
}