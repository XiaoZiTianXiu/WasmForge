// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AudioGameplayVolumeEditor : ModuleRules
{
	public AudioGameplayVolumeEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"AudioGameplayVolume",
				"ToolMenus",
			}
			);
			
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"Slate",
				"UnrealEd",
				"SlateCore",
				"PropertyEditor",
				"AudioGameplay",
			}
			);

		PrivateIncludePathModuleNames.AddRange(
			new string[]
			{
			}
			);
	}
}
