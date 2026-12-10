// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class ContentBrowserClassDataSource : ModuleRules
	{
		public ContentBrowserClassDataSource(ReadOnlyTargetRules Target) : base(Target)
		{
			ShortName = "CBClassDataSource";

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Core",
					"CoreUObject",
					"ContentBrowserData",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AssetTools",
					"CollectionManager",
					"UnrealEd",
					"Projects",
					"GameProjectGeneration",
					"ToolMenus",
					"Slate",
					"SlateCore",
				}
			);
		}
	}
}
