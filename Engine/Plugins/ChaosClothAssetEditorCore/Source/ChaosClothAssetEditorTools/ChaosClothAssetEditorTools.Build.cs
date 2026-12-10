// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ChaosClothAssetEditorTools : ModuleRules
{
	public ChaosClothAssetEditorTools(ReadOnlyTargetRules Target) : base(Target)
	{	
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"UnrealEd",
				"InputCore",
				"InteractiveToolsFramework",
				// ... add other public dependencies that you statically link with here ...
			}
			);
			
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"RenderCore",
				"Slate",
				"SlateCore",
				"Projects",
				"AdvancedPreviewScene",
				"ContentBrowser",
				"DynamicMesh",
				"EditorFramework", // FEditorModeInfo
				"EditorInteractiveToolsFramework",
				"ModelingComponentsEditorOnly", // Static/skeletal mesh tool targets
				"ModelingComponents",
				"MeshModelingTools",
				"MeshModelingToolsExp",
				"EditorStyle",
				"EditorSubsystem",
				"GeometryCore",
				"GeometryFramework",
				"LevelEditor",
				"StatusBar",
				"ToolMenus",
				"ToolWidgets",
				"WorkspaceMenuStructure",
				"ClothingSystemRuntimeCommon",
				"ClothingSystemEditorInterface",
				"ClothingSystemRuntimeInterface",
				"ChaosCloth",
				"ChaosClothAssetTools",
				"ChaosClothAssetEngine",
				"ClothingSystemEditor",
				"MeshConversion",
				"MeshDescription",
				"SkeletalMeshDescription",
				"ChaosClothAsset",
				"ChaosClothAssetDataflowNodes",
				"DataflowCore",
				"DataflowEngine",
				"DataflowEditor",
				"Chaos"				// FManagedArrayCollection::StaticType
				// ... add private dependencies that you statically link with here ...
			}
			);

		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Internal"));
	}
}
