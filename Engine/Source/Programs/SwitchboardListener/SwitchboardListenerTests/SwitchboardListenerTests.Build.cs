// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;


public class SwitchboardListenerTests : TestModuleRules
{
	static SwitchboardListenerTests()
	{
		if (InTestMode)
		{
			TestMetadata = new Metadata();
			TestMetadata.TestName = "SwitchboardListener";
			TestMetadata.TestShortName = "SwitchboardListener";
		}
	}

	public SwitchboardListenerTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(new string[] {
			"SblCore",

			"JWT",
		});

		PrivateIncludePathModuleNames.Add("LowLevelTestsRunner");
	}
}
