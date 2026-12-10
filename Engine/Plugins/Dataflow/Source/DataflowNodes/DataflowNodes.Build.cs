// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class DataflowNodes : ModuleRules
	{
		public DataflowNodes(ReadOnlyTargetRules Target) : base(Target)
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
					"DataflowEnginePlugin",
					"Engine",
					"MeshConversion",
					"MeshDescription",
					"SkeletalMeshDescription",
					"GeometryCore"
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"DynamicMesh",
					"GeometryFramework",
					"ImageCore",
					"InputCore",
					"ModelingComponents",
					"MeshConversionEngineTypes",
					"Slate",
					"SlateCore",
					"StaticMeshDescription",
				}
			);

			if (Target.bCompileAgainstEditor)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"SkeletalMeshUtilitiesCommon",
						"PropertyEditor",
					}
				);
			}
		}
	}
}
