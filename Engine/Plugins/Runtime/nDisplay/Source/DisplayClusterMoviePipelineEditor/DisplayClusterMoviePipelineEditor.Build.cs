// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class DisplayClusterMoviePipelineEditor : ModuleRules
{
	public DisplayClusterMoviePipelineEditor(ReadOnlyTargetRules ROTargetRules) : base(ROTargetRules)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"DisplayCluster",
				"DisplayClusterMoviePipeline",
				"DisplayClusterConfiguration",

				"ApplicationCore",
				"AppFramework",
				"AssetTools",
				"Core",
				"CoreUObject",
				"DesktopPlatform",
				"BlueprintGraph",
				"GraphEditor",

				"EditorFramework",
				"EditorSubsystem",
				"EditorWidgets",

				"Engine",
				"UnrealEd",

				"ImageWrapper",
				"InputCore",
				"Kismet",
				"KismetCompiler",
				"MainFrame",
				"MediaAssets",
				"MessageLog",

				"MovieRenderPipelineCore",
				"MovieRenderPipelineEditor",

				"NamingTokens",
				"NamingTokensUI",

				"PinnedCommandList",
				"Projects",
				"PropertyEditor",
				"Serialization",
				"Settings",
				"Slate",
				"SlateCore",
				"ToolMenus",
				"SubobjectEditor",
				"SubobjectDataInterface",
				"ToolWidgets",
			});
	}
}
