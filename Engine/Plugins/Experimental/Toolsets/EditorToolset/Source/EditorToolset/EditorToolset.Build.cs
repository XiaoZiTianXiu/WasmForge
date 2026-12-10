// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class EditorToolset : ModuleRules
{
	public EditorToolset(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetRegistry",
				"AssetTools",
				"AsyncFunctionResult",
				"AsyncFunctionResultEditor",
				"AudioEditor",
				"BlueprintEditorLibrary",
				"BlueprintGraph",
				"BlueprintMaterialTextureNodes",
				"CollectionManager",
				"ContentBrowser",
				"ContentBrowserData",
				"CoreUObject",
				"DataLayerEditor",
				"DataValidation",
				"EditorFramework",
				"EditorScriptingUtilities",
				"EditorSubsystem",
				"EditorViewport",
				"Engine",
				"GraphEditor",
				"ImageCore",
				"ImageWrapper",
				"InterchangeEditor",
				"InterchangeEngine",
				"InterchangePipelines",
				"Json",
				"JsonUtilities",
				"Kismet",
				"LevelEditor",
				"MaterialEditor",
				"PhysicsCore",
				"PropertyEditor",
				"RenderCore",
				"RHI",
				"SceneOutliner",
				"Slate",
				"SlateCore",
				"SkeletalMeshEditor",
				"SourceControl",
				"StaticMeshEditor",
				"StatusBar",
				"SubobjectDataInterface",
				"ToolsetCore",
				"ToolsetRegistry",
				"ToolsetRegistryEditor",
				"UMG",
				"UMGEditor",
				"UnrealEd",
				"UserAssetTagsEditor",
			}
			);
	}
}
