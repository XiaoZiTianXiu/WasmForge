// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class HarmonixDspTests : ModuleRules
{
	public HarmonixDspTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateIncludePaths.Add(System.IO.Path.Combine(GetModuleDirectory("HarmonixDspEditor"), "Private"));

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"Engine",
				"UnrealEd",
				"HarmonixDsp",
				"HarmonixDspEditor",
				"HarmonixMidi",
				"Projects",
				"SignalProcessing",
				"Json"
			}
		);
	}
}
