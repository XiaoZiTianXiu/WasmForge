// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
using System.IO;

namespace UnrealBuildTool.Rules
{
	public class DataflowEditor : ModuleRules
	{
		public DataflowEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateIncludePaths.AddRange(
				new string[] {
					Path.Combine(GetModuleDirectory("GeometryCacheEd"), "Private"),
					Path.Combine(GetModuleDirectory("SkeletalMeshModelingTools"), "Private")
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"TedsOutliner",
					"SkeletalMeshModelingTools",
					"ContentBrowser",
				}
			);

			PublicIncludePathModuleNames.AddRange(
				new string[]
				{
					"SkeletonEditor"
				}
			);

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"AdvancedPreviewScene",
					"ApplicationCore",
					"AssetDefinition",
					"AssetTools",
					"AssetRegistry",
					"BaseCharacterFXEditor",
					"BlueprintGraph",
					"Chaos",
					"Core",
					"CoreUObject",
					"DataflowCore",
					"DataflowEngine",
					"DataflowEnginePlugin",
					"DataflowNodes",
					"DataflowSimulation",
					"DetailCustomizations",
					"DeveloperSettings",
					"DynamicMesh",
					"Engine",
					"EditorFramework",
					"EditorInteractiveToolsFramework",
					"EditorStyle",
					"EditorSubsystem",
					"GeometryCache",
					"GeometryCore",
					"GeometryCollectionEngine",
					"GeometryFramework",
					"GraphEditor",
					"InputCore",
					"ImageCore",
					"InteractiveToolsFramework",
					"LevelEditor",
					"MeshDescription",
					"MeshConversion",
					"MeshModelingTools",
					"MeshModelingToolsEditorOnly",
					"MeshModelingToolsEditorOnlyExp",
					"MeshModelingToolsExp",
					"ModelingComponentsEditorOnly",
					"ModelingComponents",
					"ModelingEditorUI",
					"ModelingToolsEditorMode",
					"PlanarCut",
					"Projects",
					"PropertyEditor",
					"RenderCore",
					"RHI",
					"SceneOutliner",
					"TedsOutliner",
					"SharedSettingsWidgets",
					"SkeletonEditor",
					"Slate",
					"SlateCore",
					"StaticMeshDescription",
					"ToolMenus",
					"ToolsetCore",
					"ToolWidgets",
					"TypedElementRuntime",
					"TypedElementFramework",
					"UnrealEd",
					"WorkspaceMenuStructure",
					"XmlParser",
					"EditorWidgets",
					"KismetWidgets",      // SScrubControlPanel
					"AnimGraph", 
					"ChaosCaching", // UAnimSingleNodeInstance
					"StructUtilsEditor",
					"MessageLog",
					"AppFramework",
					"SkeletalMeshDescription",
					"SequencerWidgets",
					"TimeManagement",
					"GeometryCacheEd",
					"WidgetRegistration",
				}
			);
		}
	}
}
