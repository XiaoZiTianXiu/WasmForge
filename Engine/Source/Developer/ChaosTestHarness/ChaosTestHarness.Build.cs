// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ChaosTestHarness : TestModuleRules
{
	public ChaosTestHarness(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[] {
			"Catch2"
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"LowLevelTestsRunner",
		});

		// Temporarily link to base Chaos modules - remove once everything is moved into the new tree
		SetupModulePhysicsSupport(Target);

		bWarningsAsErrors = true;
	}
}