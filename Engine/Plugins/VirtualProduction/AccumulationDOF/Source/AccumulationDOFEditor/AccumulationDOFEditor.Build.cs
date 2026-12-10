// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class AccumulationDOFEditor : ModuleRules
{
	public AccumulationDOFEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		string RuntimeModuleDir = Path.Combine(ModuleDirectory, "..", "AccumulationDOF");

		PrivateIncludePaths.AddRange(new string[] {
			Path.Combine(RuntimeModuleDir, "Private/Rendering"),
			Path.Combine(RuntimeModuleDir, "Private/Shaders"),
			Path.Combine(RuntimeModuleDir, "Private/Utils"),
		});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AccumulationDOF",
				"CinematicCamera",
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"LevelEditor",
				"RenderCore",
				"Renderer",
				"RHI",
				"Slate",
				"SlateCore",
				"ToolMenus",
				"UnrealEd",
			}
		);
	}
}
