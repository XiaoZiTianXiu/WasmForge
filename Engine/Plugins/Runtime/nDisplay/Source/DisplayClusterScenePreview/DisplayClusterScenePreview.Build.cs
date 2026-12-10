// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class DisplayClusterScenePreview : ModuleRules
{
	public DisplayClusterScenePreview(ReadOnlyTargetRules ROTargetRules) : base(ROTargetRules)
	{
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"DisplayClusterLightCardEditorShaders",
				"DisplayClusterLightCardExtender",
				"RHI",
				"DisplayCluster"
			});

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"DisplayClusterConfiguration",

				"Core",
				"CoreUObject",
				"Engine",
				"ProceduralMeshComponent",
				"RenderCore"
			});

		if (Target.bBuildEditor == true)
		{
			PrivateDependencyModuleNames.Add("UnrealEd");
		}
	}
}
