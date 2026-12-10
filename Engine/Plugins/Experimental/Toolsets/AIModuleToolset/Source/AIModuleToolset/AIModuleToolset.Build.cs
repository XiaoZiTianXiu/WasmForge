// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class AIModuleToolset : ModuleRules
{
	public AIModuleToolset(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"AIModule",
				"ToolsetRegistry",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Engine",
				"AIGraph",
				"AssetTools",
				"BehaviorTreeEditor",
				"BlueprintGraph",
				"EnvironmentQueryEditor",
				"ToolsetRegistryEditor",
				"UnrealEd",
			}
		);
	}
}
