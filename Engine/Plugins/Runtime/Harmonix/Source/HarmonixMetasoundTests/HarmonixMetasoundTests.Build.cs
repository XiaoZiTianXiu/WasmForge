// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class HarmonixMetasoundTests : ModuleRules
{
	public HarmonixMetasoundTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"CoreUObject",
				"Engine",
				"FunctionalTesting",
				"UnrealEd",
				"AudioExtensions",
				"MetasoundEngine",
				"MetasoundEngineTest",
				"MetasoundFrontend",
				"MetasoundGenerator",
				"MetasoundGraphCore",
				"MetasoundStandardNodes",
				"HarmonixDsp",
				"HarmonixMetasound",
				"HarmonixMidi",
				"Projects",
				"SignalProcessing"
			}
		);
	}
}
