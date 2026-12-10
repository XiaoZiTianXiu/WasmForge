// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class StateGraphTests : TestModuleRules
{
	static StateGraphTests()
	{
		TestMetadata = new Metadata();
		TestMetadata.TestName = "StateGraph";
		TestMetadata.TestShortName = "State Graph";
	}

	public StateGraphTests(ReadOnlyTargetRules Target) : base(Target)
	{
		OptimizeCode = CodeOptimization.Never;

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"StateGraph"
			});
	}
}
