// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class AnimationWarpingRuntimeTests : TestModuleRules
{
	static AnimationWarpingRuntimeTests()
	{
		if (InTestMode)
		{
			TestMetadata = new Metadata();
			TestMetadata.TestName = "AnimationWarpingRuntime";
			TestMetadata.TestShortName = "Animation Warping Runtime";
		}
	}

	public AnimationWarpingRuntimeTests(ReadOnlyTargetRules Target) : base(Target, true)
	{
		bAllowUETypesInNamespaces = true;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"AnimationCore",
			"AnimGraphRuntime",
			"AnimationWarpingRuntime",
		});

		// Foot placement math helpers live in a private header of the runtime module.
		PrivateIncludePaths.Add(Path.Combine(GetModuleDirectory("AnimationWarpingRuntime"), "Private"));
	}
}
