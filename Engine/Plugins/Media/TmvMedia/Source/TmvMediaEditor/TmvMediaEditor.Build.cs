// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class TmvMediaEditor : ModuleRules
	{
		public TmvMediaEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"ApplicationCore",
					"AssetRegistry",
					"AssetTools",
					"AsyncFunctionResult",
					"ContentBrowser",
					"ContentBrowserData",
					"Core",
					"CoreUObject",
					"DesktopWidgets",
					"EditorSubsystem",
					"EditorWidgets",
					"Engine",
					"InputCore",
					"MediaAssets",
					"Projects",
					"PropertyEditor",
					"RenderCore",
					"RHI",
					"Slate",
					"SlateCore",
					"TmvMedia",
					"ToolMenus",
					"UnrealEd",
					"WorkspaceMenuStructure",
				});
		}
	}
}
