// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class GameplayInteractionsModule : ModuleRules
	{
		public GameplayInteractionsModule(ReadOnlyTargetRules Target) : base(Target)
		{
			ShortName = "GameplayInteractions";

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"AIModule",
					"ContextualAnimation",
					"Core",
					"CoreUObject",
					"Engine",
					"GameplayStateTreeModule",
					"GameplayTags",
					"GameplayTasks",
					"NavCorridor",
					"NavigationSystem",
					"SmartObjectsModule",
					"StateTreeModule",
				}
			);
		}
	}
}
