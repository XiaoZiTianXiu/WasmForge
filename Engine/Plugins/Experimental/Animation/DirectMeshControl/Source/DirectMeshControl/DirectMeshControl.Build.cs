// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class DirectMeshControl : ModuleRules
{
	public DirectMeshControl(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"ModelingComponents"
		});
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ComputeFramework",
				"Core",
				"CoreUObject",
				"DeveloperSettings",
				"DynamicMesh",
				"EditorInteractiveToolsFramework",
				"EditorSubsystem",
				"Engine",
				"GeometryCore",
				"GeometryFramework",
				"InputCore",
				"InteractiveToolsFramework",
				"MeshConversion",
				"MeshDescription",
				"MeshModelingToolsEditorOnly",
				"ModelingToolsEditorMode",
				"OptimusCore",
				"Persona",
				"RenderCore",
				"SkeletalMeshDescription",
				"SkeletalMeshModelingTools",
				"SkeletalMeshUtilitiesCommon",
				"Slate",
				"SlateCore",
				"StaticMeshDescription",
				"UnrealEd"
			}
		);
	}
}
