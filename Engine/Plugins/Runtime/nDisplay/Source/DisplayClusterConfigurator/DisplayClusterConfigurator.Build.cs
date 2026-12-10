// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class DisplayClusterConfigurator : ModuleRules
{
	public DisplayClusterConfigurator(ReadOnlyTargetRules ROTargetRules) : base(ROTargetRules)
	{
		// Types used by the public script API (DisplayClusterConfiguratorEditorSubsystem.h, DisplayClusterConfiguratorScriptTypes.h)
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"DisplayCluster",
				"DisplayClusterConfiguration",
				"EditorSubsystem",
				"Engine",
				"MediaAssets",
				"MediaIOCore",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"DisplayClusterModularFeaturesEditor",
				"DisplayClusterProjection",
				"DisplayClusterWarp",

				"AdvancedPreviewScene",
				"ApplicationCore",
				"AppFramework",
				"AssetDefinition",
				"AssetTools",
				"CinematicCamera",
				"ClassViewer",
				"ColorGradingEditor",
				"DataValidation",
				"DesktopPlatform",
				"BlueprintGraph",
				"GraphEditor",
				"EditorFramework",
				
				"EditorWidgets",
				"EngineAssetDefinitions",
				"ImageWrapper",
				"InputCore",
				"Kismet",
				"KismetCompiler",
				"MainFrame",
				"MessageLog",
				"Networking",
				"PinnedCommandList",
				"Projects",
				"PropertyEditor",
				"Serialization",
				"Settings",
				"Slate",
				"SlateCore",
				"StructUtilsEditor",
				"ToolMenus",
				"UnrealEd",
				"SubobjectEditor",
				"SubobjectDataInterface",
				"ToolWidgets",
				"ProceduralMeshComponent",
			});
	}
}
