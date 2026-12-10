// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class GameplayInsights : ModuleRules
	{
		public GameplayInsights(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"InputCore",
				"SlateCore",
				"Slate",
				"TraceLog",
				"TraceAnalysis",
				"TraceServices",
				"TraceInsights",
				"TraceInsightsCore",
				"AssetRegistry",
				"ApplicationCore",
				"RewindDebuggerInterface",
				"ToolWidgets"
			});

			PublicIncludePathModuleNames.AddRange(
				new string[]
				{
					"TraceServices"
				}
			);

			if (Target.bCompileAgainstEngine)
			{
				PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Engine",
					"CoreUObject",
				});
			}

			if (Target.bCompileAgainstEditor)
			{
				PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"AnimationBlueprintEditor",
					"Persona",
					"EditorFramework",
					"UnrealEd",
  					"GameplayInsightsEditor",
					"EditorWidgets",
					"ToolMenus",
					"Kismet",
					"SubobjectEditor",
					"AnimGraph",
					"AnimGraphRuntime"
				});
			}
		}
	}
}

