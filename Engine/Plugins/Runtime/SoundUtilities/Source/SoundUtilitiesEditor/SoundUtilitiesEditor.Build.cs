// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class SoundUtilitiesEditor : ModuleRules
	{
		public SoundUtilitiesEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"EditorFramework",
					"UnrealEd",
					"AssetDefinition",
					"AudioEditor",
					"SoundUtilities",
					"AudioMixer",
					"Slate",
					"SlateCore",
					"ContentBrowser",
					"ToolMenus",
				}
			);

			PrivateIncludePathModuleNames.AddRange(
				new string[]
				{
					"AssetTools",
					"AudioEditor",
				}
			);
		}
	}
}