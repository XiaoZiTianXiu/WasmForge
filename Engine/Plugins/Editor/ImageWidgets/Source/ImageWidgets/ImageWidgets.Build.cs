// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ImageWidgets : ModuleRules
{
	// Set this flag to true to force building the ColorViewer sample. Otherwise, it will only be built in Debug builds. 
	private const bool ForceBuildColorViewerSample = false;

	public ImageWidgets(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			[
				"Core",
				"Slate",
				"SlateCore",
				"UnrealEd"
			]
		);

		PrivateDependencyModuleNames.AddRange(
			[
				"ApplicationCore",
				"CoreUObject",
				"Engine",
				"InputCore"
			]
		);

		bool bBuildColorViewerSample = ForceBuildColorViewerSample || Target.Configuration == UnrealTargetConfiguration.Debug;
		if (bBuildColorViewerSample)
		{
			PrivateDependencyModuleNames.AddRange(
				[
					"Projects",
					"WorkspaceMenuStructure"
				]
			);
		}
		PublicDefinitions.Add(bBuildColorViewerSample ? "IMAGE_WIDGETS_BUILD_COLOR_VIEWER_SAMPLE=1" : "IMAGE_WIDGETS_BUILD_COLOR_VIEWER_SAMPLE=0");
	}
}