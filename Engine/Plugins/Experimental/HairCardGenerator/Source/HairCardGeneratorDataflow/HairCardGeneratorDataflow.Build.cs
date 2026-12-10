// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class HairCardGeneratorDataflow: ModuleRules
	{
		public HairCardGeneratorDataflow(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateIncludePaths.AddRange(new string[] {
				System.IO.Path.Combine(GetModuleDirectory("HairCardGeneratorEditor"), "Private"),
			});
			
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
					"DataflowEnginePlugin",
					"HairStrandsCore",
					"HairStrandsDataflow",
					"HairStrandsEditor",
					"HairCardGeneratorEditor",
					"HairCardGeneratorFramework",
					"Engine",
					"GeometryCore",
					"PlanarCut",
					"GeometryFramework"
				}
			);
		}
	}
}