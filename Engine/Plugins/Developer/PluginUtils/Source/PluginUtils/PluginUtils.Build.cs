// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class PluginUtils : ModuleRules
	{
		public PluginUtils(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[] {
					"Projects",
					"Core",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"AssetRegistry",
					"AssetTools",
					"CoreUObject",
					"DesktopPlatform",
					"EditorScriptingUtilities",
					"Engine",
					"GameProjectGeneration",
					"GameplayTags",
					"SourceControl",
					"SubobjectDataInterface",
					"UnrealEd"
				}
			);
			
			if (Target.bBuildEditor && Target.bCompilePython)
			{
				PrivateDependencyModuleNames.Add("PythonScriptPlugin");
				PublicDefinitions.Add("COMPILE_PYTHON=1");
			}
			else
			{
				PublicDefinitions.Add("COMPILE_PYTHON=0");
			}
		}
	}
}
