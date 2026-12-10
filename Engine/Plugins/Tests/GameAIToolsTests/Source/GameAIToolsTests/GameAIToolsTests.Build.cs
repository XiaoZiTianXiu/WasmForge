// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class GameAIToolsTests : ModuleRules
	{
		public GameAIToolsTests(ReadOnlyTargetRules Target) : base(Target)
		{
			PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AIGraph",
					"AIModule",
					"ApplicationCore",
					"AssetTools",
					"BehaviorTreeEditor",
					"BlueprintGraph",
					"Core",
					"CoreUObject",
					"Engine",
					"EnvironmentQueryEditor",
					"GraphEditor",
					"Slate",
					"SlateCore",
					"UnrealEd",
				}
			);

			// the EQS copy-paste test drives FEnvironmentQueryEditor, which its module keeps private
			PrivateIncludePaths.Add(System.IO.Path.Combine(GetModuleDirectory("EnvironmentQueryEditor"), "Private"));
			// the blackboard scripting test listens to the module-private OnBlackboardKeyChanged that refreshes open Blackboard views
			PrivateIncludePaths.Add(System.IO.Path.Combine(GetModuleDirectory("BehaviorTreeEditor"), "Private"));
		}
	}
}
