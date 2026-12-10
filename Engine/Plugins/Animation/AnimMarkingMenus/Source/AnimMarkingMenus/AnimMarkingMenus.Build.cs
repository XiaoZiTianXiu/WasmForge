// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AnimMarkingMenus : ModuleRules
{
	public AnimMarkingMenus(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				// The pivot entry calls UInteractiveToolManager directly.
				"InteractiveToolsFramework",
				"Slate",
				"SlateCore",
				"ToolMenus",
				"UnrealEd",
				"LevelEditor",
				"ControlRig",
				"ControlRigEditor",
				"MarkingMenus",
				"MarkingMenusLevelEditor",
				// The Blend Sliders menu: names and its submenu entry.
				"MarkingMenusSequencer",
				// ControlRigEditMode.h includes IPersonaEditMode.h, and ControlRigEditor depends on Persona only privately.
				"Persona",
			}
		);
	}
}
