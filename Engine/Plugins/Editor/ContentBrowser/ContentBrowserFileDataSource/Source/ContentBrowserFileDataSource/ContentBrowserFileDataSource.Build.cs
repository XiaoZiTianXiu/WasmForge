// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class ContentBrowserFileDataSource : ModuleRules
	{
		public ContentBrowserFileDataSource(ReadOnlyTargetRules Target) : base(Target)
		{
			ShortName = "CBFileDataSource";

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
					"Slate",
					"SlateCore",
					"SourceControl",
					"SourceControlWindows",
					"ToolMenus",
					"UnrealEd",
					"UncontrolledChangelists",
				}
			);

			PrivateIncludePathModuleNames.AddRange(
				new string[]
				{
					"DirectoryWatcher",
				}
			);
			
			DynamicallyLoadedModuleNames.AddRange(
				new string[]
				{
					"DirectoryWatcher",
				}
			);
		}
	}
}
