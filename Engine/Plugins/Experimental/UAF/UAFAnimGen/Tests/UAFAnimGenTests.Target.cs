// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatforms(UnrealPlatformClass.All)]
public class UAFAnimGenTestsTarget : TestTargetRules
{
	public UAFAnimGenTestsTarget(TargetInfo Target) : base(Target)
	{
		bUsePlatformFileStub = true;
		bMockEngineDefaults = true;

		bCompileAgainstEngine = true;
		bCompileAgainstApplicationCore = true;

#if !UE_6_0_OR_LATER
		// UE6 deprecates bTestsRequireEngine (bCompileAgainstEngine is enough there).
		// UE5's LowLevelTestsRunner still checks it before adding its Engine dependency.
		bTestsRequireEngine = true;
#endif

		bWarningsAsErrors = true;

	    // Setup like any other target: set compilation flags, global definitions etc.
        GlobalDefinitions.Add("CATCH_CONFIG_ENABLE_BENCHMARKING=1");
	}
}
