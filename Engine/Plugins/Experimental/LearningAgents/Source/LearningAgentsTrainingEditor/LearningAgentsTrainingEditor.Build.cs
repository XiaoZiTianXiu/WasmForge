// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class LearningAgentsTrainingEditor : ModuleRules
{
	public LearningAgentsTrainingEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(
			new string[] {
			});

		PrivateIncludePaths.AddRange(
			new string[] {
			});

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"Learning",
				"LearningAgents",
				"LearningTraining",
				"LearningAgentsTraining",
				"Slate",
				"SlateCore",
				"EditorStyle",
				"PropertyEditor",
				"UnrealEd",
				"UMG"
			});

		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
			});
	}
}
