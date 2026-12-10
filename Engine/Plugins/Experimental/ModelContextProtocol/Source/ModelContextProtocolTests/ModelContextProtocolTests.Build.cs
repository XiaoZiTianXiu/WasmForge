// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ModelContextProtocolTests : ModuleRules
{
	public ModelContextProtocolTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core"
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Analytics",
				"AnalyticsET",
				"Json",
				"JsonUtilities",
				"HTTPServer",
				"HTTP",
				"ImageWrapper",
				"ModelContextProtocol",
				"Sockets",
				"ToolsetRegistry"
			});

		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "..", "ModelContextProtocol", "Private", "Tests"));

		// Access to the base ModelContextProtocol module's private headers so tests can
		// include ModelContextProtocolToolsetRegistryAdapter.h without exporting it.
		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "..", "ModelContextProtocol", "Private"));
	}
}
