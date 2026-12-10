// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

[SupportedPlatforms(UnrealPlatformClass.All)]
public class UAFAllTestsTarget : TestTargetRules
{
	static UAFAllTestsTarget()
	{
		if (TestModuleRules.InTestMode)
		{
			TestMetadata = new TestModuleRules.Metadata
			{
				TestName = "UAFAll",
				TestShortName = "UAF All",
				ModularLinkingPlatforms = { UnrealTargetPlatform.Win64 }
			};
		}
	}
	public UAFAllTestsTarget(TargetInfo Target) : base(Target)
	{
		bUsePlatformFileStub = true;
		bMockEngineDefaults = true;

		bCompileAgainstEngine = true;
		bCompileAgainstApplicationCore = true;

#if !UE_6_0_OR_LATER
		bTestsRequireEngine = true;
#endif

		bWarningsAsErrors = true;

		GlobalDefinitions.Add("CATCH_CONFIG_ENABLE_BENCHMARKING=1");
		GlobalDefinitions.Add("WITH_SERIALIZE_FROM_MISMATCHED_TAG=1");
		GlobalDefinitions.Add("UAF_COMBINED_TARGET=1");

		LaunchModuleName = "UAFTests";

		// Enable all UAF sub-plugins so UBT can discover their test modules.
		EnablePlugins.AddRange(new string[]
		{
			"UAFAnimNode",
			"UAFAnimGen",
			"UAFAnimGraph",
			"UAFChooser",
			"UAFControlRig",
			"UAFLayering",
			"UAFMass",
			"UAFMirroring",
			"UAFPoseSearch",
			"UAFStateTree",
			"UAFWarping",
		});

		ExtraModuleNames.AddRange(new string[]
		{
			"UAFAnimNodeTests",
			"UAFAnimGenTests",
			"UAFAnimGraphTests",
			"UAFChooserTests",
			"UAFControlRigTests",
			"UAFLayeringTests",
			"UAFMassTests",
			"UAFMirroringTests",
			"UAFPoseSearchTests",
			"UAFStateTreeTests",
			"UAFWarpingTests",
		});
	}
}
