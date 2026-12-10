// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class GlobalConfigurationDataTests : TestModuleRules
{
	static GlobalConfigurationDataTests()
	{
		TestMetadata = new Metadata()
		{
			TestName = "GlobalConfigurationData",
			TestShortName = "GlobalConfigurationData"
		};
	}

	public GlobalConfigurationDataTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"GlobalConfigurationDataCore"
			});
	}
}