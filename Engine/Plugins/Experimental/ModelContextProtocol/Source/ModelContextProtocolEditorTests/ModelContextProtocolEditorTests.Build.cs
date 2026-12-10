// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ModelContextProtocolEditorTests : ModuleRules
{
	public ModelContextProtocolEditorTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// ModelContextProtocolModalDialogPumpTests.cpp includes Mac/CocoaThread.h on Mac (for MainThreadCall and ProcessGameThreadEvents), which pulls in Cocoa.
		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			bRequiresPlatformSDK = true;
		}

		// Include paths for shared test utilities and mocks from ModelContextProtocolTests
		PrivateIncludePaths.Add(System.IO.Path.Combine(PluginDirectory, "Source", "ModelContextProtocolTests", "Private"));

		// Access to ModelContextProtocolEditor private headers so tests can reference sentinel name constants and exercise UCommandlet testable entry points.
		PrivateIncludePaths.Add(System.IO.Path.Combine(PluginDirectory, "Source", "ModelContextProtocolEditor", "Private"));

		// Access to base ModelContextProtocol private headers so editor tests that exercise
		// the moved ToolsetRegistry adapter / tool search can still include them.
		PrivateIncludePaths.Add(System.IO.Path.Combine(PluginDirectory, "Source", "ModelContextProtocol", "Private"));

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core"
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"Json",
				"JsonUtilities",
				"HTTPServer",
				"HTTP",
				"ModelContextProtocol",
				"ModelContextProtocolEngine",
				"ModelContextProtocolEditor",
				"ModelContextProtocolTests",
				"PropertyEditor",
				"Sockets"
			});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"UnrealEd",
					"Slate",
					"SlateCore",
					"TypedElementFramework",
					"TypedElementRuntime",
					"ToolsetRegistry",
					"ToolsetRegistryEditor"
				});
		}
	}
}
