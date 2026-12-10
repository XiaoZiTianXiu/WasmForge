// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AnimBlueprintToolset : ModuleRules
{
	public AnimBlueprintToolset(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// Property bindings are stored in a class of AnimGraph that has no public header. AnimGraph names this plugin's
		// FAnimGraphEditorUtils as a friend of it, and the plugin reads that header to reach the stored bindings.
		PrivateIncludePaths.Add(System.IO.Path.Combine(EngineDirectory, "Source", "Editor", "AnimGraph", "Private"));
		PrivateIncludePaths.Add(System.IO.Path.Combine(EngineDirectory, "Source", "Editor", "AnimGraph", "Internal"));

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"GraphDsl",
				"ToolsetRegistry",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AnimGraph",
				"AnimGraphRuntime",
				"BlendStack",
				"BlendStackEditor",
				"BlueprintEditorLibrary",
				"BlueprintGraph",
				// Transition rules are written and read by the Blueprint dialect's expression engine.
				"BlueprintToolsets",
				"PropertyAccessNode",
				"UnrealEd",
			}
		);
	}
}
