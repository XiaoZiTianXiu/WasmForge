// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
using UnrealBuildTool;

public class IoStoreOnDemandTests : TestModuleRules
{
	static IoStoreOnDemandTests()
	{
		TestMetadata = new Metadata();
		TestMetadata.TestName = "IoStoreOnDemand";
		TestMetadata.TestShortName = "IoStoreOnDemand";
	}

	public IoStoreOnDemandTests(ReadOnlyTargetRules Target) : base(Target)
	{
		OptimizeCode = CodeOptimization.Never;

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"IoStoreOnDemand",
			});
	}
}
