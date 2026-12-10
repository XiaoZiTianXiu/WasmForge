// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class TerminalTests : ModuleRules
{
	public TerminalTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// The IME context under test is a private header of the Terminal module.
		string TerminalModuleDirectory = GetModuleDirectory("Terminal");
		string TerminalPrivateDirectory = Path.Combine(TerminalModuleDirectory, "Private");
		PrivateIncludePaths.Add(TerminalPrivateDirectory);

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core"
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"ApplicationCore",
				"CoreUObject",
				"Engine",
				"InputCore",
				"Slate",
				"SlateCore",
				"Terminal",
				"UnrealEd"
			});
	}
}
