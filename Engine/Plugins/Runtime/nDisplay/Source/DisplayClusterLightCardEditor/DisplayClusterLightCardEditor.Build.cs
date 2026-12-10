// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class DisplayClusterLightCardEditor : ModuleRules
{
	public DisplayClusterLightCardEditor(ReadOnlyTargetRules ROTargetRules) : base(ROTargetRules)
	{
		// Types used by the public script API (DisplayClusterLightCardEditorSubsystem.h, LightCardTemplates/DisplayClusterLightCardTemplate.h)
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"DisplayCluster",
				"DisplayClusterLightCardExtender",
				"EditorSubsystem",
				"Engine",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[] {

				"AdvancedPreviewScene",
				"ApplicationCore",
				"AppFramework",
				"DisplayClusterConfiguration",
				"DisplayClusterOperator",
				"DisplayClusterLightCardEditorShaders",
				"DisplayClusterScenePreview",
				"EditorStyle",
				"InputCore",
				"OpenCV",
				"OpenCVHelper",
				"ProceduralMeshComponent",
				"PropertyEditor",
				"RenderCore",
				"Renderer",
				"RHI",
				"SceneOutliner",
				"Slate",
				"SlateCore",
				"UMG",
				"UnrealEd",
				"ToolMenus",
				"ToolWidgets",
				"WorkspaceMenuStructure"
			});

		PrivateIncludePaths.AddRange(
			new string[] {
			}
		);
	}
}
