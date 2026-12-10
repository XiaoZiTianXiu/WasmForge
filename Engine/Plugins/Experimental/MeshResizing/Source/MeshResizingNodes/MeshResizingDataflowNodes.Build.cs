// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
public class MeshResizingDataflowNodes : ModuleRules
{
	public MeshResizingDataflowNodes(ReadOnlyTargetRules Target) : base(Target)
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
			}
		);
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"DataflowCore",
				"DataflowEngine",
				"DataflowNodes",
				"DynamicMesh",
				"GeometryFramework",
				"MeshConversion",
				"MeshConversionEngineTypes",
				"MeshResizingCore",
				"DynamicMesh",
				"ImageCore"
			}
			);

		if(Target.bCompileAgainstEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"DataflowEditor",
				}
				);
		}
	}
}
