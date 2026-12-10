// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class EditorTRSGizmo : ModuleRules
{
	public EditorTRSGizmo(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"DeveloperSettings",
				"EditorInteractiveToolsFramework",
				"GeometryCore"
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AnimationCore",
				"CoreUObject",
				"EditorFramework",
				"Engine",
				"InputCore",
				"InteractiveToolsFramework",
				"RenderCore",
				"Slate",
				"SlateCore",
				"TypedElementFramework",
				"TypedElementRuntime",
				"UnrealEd"
			});
	}
}
