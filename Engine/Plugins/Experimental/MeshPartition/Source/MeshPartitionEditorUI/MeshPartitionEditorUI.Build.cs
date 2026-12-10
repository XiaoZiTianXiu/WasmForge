// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MeshPartitionEditorUI : ModuleRules
{
	public MeshPartitionEditorUI(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		bAllowUETypesInNamespaces = true;
		
		PublicIncludePaths.AddRange(
			new string[] {
			}
			);
		
		PrivateIncludePaths.AddRange(
			new string[] {
			}
			);
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
			}
			);
			
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"DynamicMesh",
				"Engine",
				"GeometryCore",
				"GeometryFramework",
				"GeometryAlgorithms",
				"GeometryScriptingEditor",
				"InputCore",
				"MeshPartition",
				"MeshPartitionEditor",
				"MeshConversion",
				"PropertyEditor",
				"RenderCore",
				"Renderer",
				"RHI",
				"ToolMenus",
				"Slate",
				"SlateCore",
				"SourceControl",
				"TypedElementFramework",
				"TypedElementRuntime",
				"UnrealEd",
				"Projects",
				"LevelEditor",
				"SceneOutliner",
				"WorkspaceMenuStructure",
				"TedsEditorCompatibility",
				"TedsTableViewer",
				"TedsQueryStack",
				"TedsActorCompatibility",
				"TedsOutliner",
				"ToolWidgets",
				"ModelingEditorUI"
			}
			);
		
		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
			}
			);
	}
}
