// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
public class MeshResizingEditorTools : ModuleRules
{
	public MeshResizingEditorTools(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicIncludePathModuleNames.AddRange(
			new string[]
			{
			}
		);

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"GeometryCore",
				"UnrealEd",
			}
		);
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"DataflowCore",
				"DataflowEngine",
				"DataflowEditor",
				"DynamicMesh",
				"GeometryFramework",
				"InteractiveToolsFramework",
				"MeshModelingTools",
				"MeshResizingCore",
				"MeshResizingDataflowNodes",
				"ModelingComponents",
				"Slate",
				"SlateCore",
			}
			);
	}
}
