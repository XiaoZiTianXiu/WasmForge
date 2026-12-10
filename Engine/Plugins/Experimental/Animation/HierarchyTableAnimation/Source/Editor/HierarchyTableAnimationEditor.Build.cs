// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using EpicGames.Core;
using UnrealBuildTool;

public class HierarchyTableAnimationEditor : ModuleRules
{
	public HierarchyTableAnimationEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		ShortName = "HTAnimEd";

		PrivateDependencyModuleNames.AddAll(
			"AssetDefinition",
			"Core",
			"CoreUObject",
			"Engine",
			"EditorWidgets",
			"InputCore",
			"Slate",
			"SlateCore",
			"UnrealEd",
			"HierarchyTableRuntime",
			"HierarchyTableEditor",
			"HierarchyTableAnimationRuntime",
			"ToolMenus",
			"PropertyEditor",
			"Persona"
		);
	}
}
