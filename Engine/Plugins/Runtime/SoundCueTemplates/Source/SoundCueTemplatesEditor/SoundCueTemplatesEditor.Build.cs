// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class SoundCueTemplatesEditor : ModuleRules
{
	public SoundCueTemplatesEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"SoundCueTemplates",
				"AudioEditor",
				"AssetDefinition",
				"ToolMenus"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				
				"Engine",
				"EditorSubsystem",
				"GameProjectGeneration",
				"UnrealEd",
				"Slate",
				"SlateCore",
				"ContentBrowser"
			}
		);

		PrivateIncludePathModuleNames.AddRange(
			new string[] {
				"AssetTools"
			}
		);
	}
}
