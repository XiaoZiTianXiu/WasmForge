// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class SceneCaptureToolset : ModuleRules
{
	public SceneCaptureToolset(ReadOnlyTargetRules Target) : base(Target)
	{
		// UE 5.9 compat: selects the 5.9 side of this module's compat hunks
		PrivateDefinitions.Add("UE59_COMPAT=1");
		ForceIncludeFiles.Add(System.IO.Path.Combine(ModuleDirectory, "Private", "UE59Compat.h"));

		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// Dependencies required by the shared internal capture types.
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"ToolsetRegistry",
				// The recording tools' async result derives from UAsyncFunctionResult.
				"AsyncFunctionResult",
			}
		);

		// ImageWrapper and CinematicCamera are also used by the automation tests.
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ImageWrapper",
				"ImageCore",
				"CinematicCamera",
				"MediaToolsetVideo",
				"MovieSceneCapture",
				"RenderCore",
				"RHI",
				"Renderer",
				"Slate",
				"SlateCore",
				"ToolsetCore",
			}
		);

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"EditorViewport",
					"LevelEditor",
					"UnrealEd",
				}
			);
		}
	}
}
