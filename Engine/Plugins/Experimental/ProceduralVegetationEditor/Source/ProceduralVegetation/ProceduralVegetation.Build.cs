// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class ProceduralVegetation : ModuleRules
	{
		public ProceduralVegetation(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"DynamicWind"
				});

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Chaos",
					"ChaosCore",
					"Core",
					"CoreUObject",
					"Engine",
					"GeometryCore",
					"GeometryFramework",
					"Json",
					"JsonUtilities",
					"MeshDescription",
					"MeshConversionEngineTypes",
					"ModelingComponents",
					"PCG",
					"RenderCore",
					"StaticMeshDescription",
					"RHI",
					"Projects",
					"ImageCore"
				}
			);
		}
	}
}