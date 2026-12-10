// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class DataprepGeometryOperations : ModuleRules
	{
		public DataprepGeometryOperations(ReadOnlyTargetRules Target) : base(Target)
		{
			ShortName = "DataprepGO";

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"DataprepCore",
					"DataprepLibraries",
					"DynamicMesh",
					"EditorScriptingUtilities",
					"Engine",
					"GeometryCore",
					"MeshConversion",
					"MeshDescription",
					"MeshMergeUtilities",
					"MeshModelingTools",
					"MeshModelingToolsExp",
					"MeshUtilitiesCommon",
					"ModelingOperators",
					"ModelingOperatorsEditorOnly",
					"MeshReductionInterface",
					"StaticMeshDescription",
					"UnrealEd",
				}
			);

			bool bWithProxyLOD = Target.Platform == UnrealTargetPlatform.Win64;
			PrivateDefinitions.Add("WITH_PROXYLOD=" + (bWithProxyLOD ? '1' : '0'));
			if (bWithProxyLOD)
			{
				// For boost:: and TBB:: code
				bUseRTTI = true;

				PrivateDependencyModuleNames.AddRange(
					new string[] {
						"ProxyLODMeshReduction",
					}
				);
			}
		}
	}
}
