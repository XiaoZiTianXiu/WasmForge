// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class PCGGeometryScriptInterop : ModuleRules
	{
		public PCGGeometryScriptInterop(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"Engine",
					"GeometryScriptingCore",
					"Projects",
					"RenderCore",
					"RHI",
					"PCG",
					"ModelingOperators"
				});

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"DynamicMesh",
					"GeometryAlgorithms",
					"GeometryCore",
					"GeometryFramework",
					"ModelingComponents"
				}
			);

			if (Target.bBuildEditor == true)
			{
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"AdvancedPreviewScene",
						"UnrealEd",
						"PCGEditor"
					}
				);
			}
		}
	}
}
