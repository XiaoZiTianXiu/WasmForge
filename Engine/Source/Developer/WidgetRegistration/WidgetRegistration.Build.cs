// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class WidgetRegistration : ModuleRules
{
	public WidgetRegistration(ReadOnlyTargetRules Target) : base(Target)
	{		
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"SlateCore",
				"Core",
				"Slate",
				"Engine",
				"ToolMenus",
				"CoreUObject",
				"EditorConfig"
			});

		PublicIncludePathModuleNames.AddRange(
			new string[] {
				"ToolMenus",
			});
	}
}