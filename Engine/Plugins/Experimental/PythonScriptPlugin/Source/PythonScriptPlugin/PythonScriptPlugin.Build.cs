// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
using UnrealBuildTool;

namespace UnrealBuildTool.Rules
{
	public class PythonScriptPlugin : ModuleRules
	{
		public PythonScriptPlugin(ReadOnlyTargetRules Target) : base(Target)
		{
			// UE59 compat: selects the 5.9 side of the plugin's compat hunks (UE59_COMPAT)
			PrivateDefinitions.Add("UE59_COMPAT=1");

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"AsyncFunctionResult",
					"Core",
					"CoreUObject",
					"Engine",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"Analytics",
					"AssetRegistry",
					"Projects",
					"Python3",
					"Slate",
					"SlateCore",
					"InputCore",
					"Sockets",
					"Networking",
					"Json",
					"DeveloperSettings"
				}
			);

			if (Target.bBuildEditor == true)
			{
				PrivateIncludePathModuleNames.AddRange([
					"MainFrame", // IMainFrameModule
				]);

				PublicDependencyModuleNames.AddRange(
					new string[] {
						"ToolMenus"
					}
				);

				PrivateDependencyModuleNames.AddRange(
					new string[] {
						"DesktopPlatform",
						"LevelEditor",
						"EditorFramework",
						"UnrealEd",
						"PropertyEditor",
						"EditorSubsystem",
						"BlueprintGraph",
						"KismetCompiler", // UE59 compat: UE6 deleted the module (55683557); 5.9 still has it
						"AssetTools",
						"ContentBrowserData",
						"ContentBrowserFileDataSource",
						"SourceControl",
					}
				);
			}
		}
	}
}
