// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class AITestSuite : ModuleRules
	{
        public AITestSuite(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Engine",
					"GameplayTasks",
					"AIModule",
				}
				);
			
			// CQTest links EngineSettings only when the editor is built, so it cannot link in a game target.
			bool bUseCQTest = Target.bBuildDeveloperTools && Target.bBuildEditor;
			if (bUseCQTest)
			{
				PrivateDependencyModuleNames.Add("CQTest");
			}

			PrivateDefinitions.Add("WITH_AITESTSUITE_CQTEST=" + (bUseCQTest ? "1" : "0"));

			PrecompileForTargets = PrecompileTargetsType.Any;

			PublicDefinitions.Add("WITH_AITESTSUITE 1");
		}
	}
}
