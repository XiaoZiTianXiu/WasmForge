// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MediaViewer : ModuleRules
{
	public MediaViewer(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(
			new[]
			{
				"Core",
				"CoreUObject"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new[]
			{
				"AppFramework",
				"ApplicationCore",
				"ContentBrowser",
				"ContentBrowserData",
				"EditorWidgets",
				"Engine",
				"ImageCore",
				"ImgMedia",
				"InputCore",
				"LevelEditor",
				"MediaAssets",
				"MediaCompositing",
				"MediaPlayerEditor",
				"MediaStream",
				"Projects",
				"PropertyEditor",
				"RenderCore",
				"RHI",
				"SlateCore",
				"Slate",
				"TimeManagement",
				"ToolWidgets",
				"WorkspaceMenuStructure",
				"UMG",
				"UnrealEd"
			}
		);

		// CQTest is a Developer module; only link it when developer/editor tools are being built
		// so that it is never pulled into shipping or game-client binaries.
		if (Target.bBuildEditor && Target.bBuildDeveloperTools)
		{
			PrivateDependencyModuleNames.Add("CQTest");
		}
	}
}
