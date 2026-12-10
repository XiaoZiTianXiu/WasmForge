// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
using System;

namespace UnrealBuildTool.Rules
{
	public class DirectLinkExtensionEditor : ModuleRules
	{
		public DirectLinkExtensionEditor(ReadOnlyTargetRules Target)
			: base(Target)
		{

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Engine",
					"InputCore",
				}
			);

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"ContentBrowser",
					"Core",
					"CoreUObject",
					"DirectLink",
					"DirectLinkExtension",
					"ExternalSource",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"ContentBrowserData",
					"EditorStyle",
					"EditorWidgets",
					"MainFrame",
					"Projects",
					"PropertyEditor",
					"Slate",
					"SlateCore",
					"ToolMenus",
					"UnrealEd",
				}
			);
		}
	}
}