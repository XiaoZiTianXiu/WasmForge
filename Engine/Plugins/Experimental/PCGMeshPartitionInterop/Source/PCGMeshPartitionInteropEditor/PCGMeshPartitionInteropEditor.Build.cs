// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class PCGMeshPartitionInteropEditor: ModuleRules
	{
		public PCGMeshPartitionInteropEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
			bAllowUETypesInNamespaces = true;

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"EditorSubsystem",
					"Engine",
					"PCG",
					"MeshPartition",
					"MeshPartitionEditor",
					"GeometryCore",
					"GeometryFramework",
				}
			);
			
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"MeshConversion",
					"MeshConversionEngineTypes",
					"MeshTerrainMode",
					"ModelingToolsEditorMode",
					"PCGEditor",
					"PCGMeshPartitionInterop",
					"PCGGeometryScriptInterop",
					"Slate",
					"SlateCore",
					"UnrealEd", // GEditor
				}
			);
		}
	}
}
