// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class GeometryCollectionEditor : ModuleRules
	{
        public GeometryCollectionEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetDefinition",
					"Core",
					"CoreUObject",
				    "Slate",
				    "SlateCore",
				    "Engine",
					"EditorFramework",
					"UnrealEd",
				    "PropertyEditor",
				    "RenderCore",
				    "RHI",
                    "GeometryCollectionEngine",
                    "RawMesh",
				    "AssetTools",
				    "AssetRegistry",
				    "SceneOutliner",
					"EditorStyle",
					"ToolMenus",
					"Chaos",
					"MeshDescription",
					"StaticMeshDescription",
					"LevelEditor",
					"InputCore",
					"GraphEditor",
					"DataflowCore",
					"DataflowEngine",
					"DataflowEditor",
				}
			);
			
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"ContentBrowser",
					"EditorScriptingUtilities",
					"DynamicMesh",
					"FractureEngine",
					"GeometryCore",
					"GeometryFramework",
					"MeshModelingTools",
					"ModelingComponentsEditorOnly",
					"ModelingComponents",
					"ModelingToolsEditorMode",
					"GeometryCollectionNodes",
					"DataflowMedialSkeleton"
				}
			);

			PrivateDefinitions.Add("CHAOS_INCLUDE_LEVEL_1=1");
		}
	}
}
