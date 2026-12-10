// Copyright Epic Games, Inc. All Rights Reserved.
using System;
using System.IO;
using UnrealBuildTool;

public class UEOpenAPV : ModuleRules
{
	public UEOpenAPV(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		string IncPath = Path.Combine(ModuleDirectory, "Deploy/include");

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicSystemIncludePaths.Add(IncPath);

			string ArchPath = "Win64"; //(Target.Architecture == UnrealArch.Arm64) ? "WinArm64" : "Win64";
			string LibPath = Path.Combine(ModuleDirectory, "Deploy", ArchPath, "lib");
			PublicAdditionalLibraries.Add(Path.Combine(LibPath, "oapv", "oapv.lib"));
		}
		else if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			PublicSystemIncludePaths.Add(IncPath);

			// Universal (arm64 + x86_64).
			string LibPath = Path.Combine(ModuleDirectory, "Deploy", "Mac", "lib");
			PublicAdditionalLibraries.Add(Path.Combine(LibPath, "oapv", "liboapv.a"));
		}
		else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Unix))
		{
			PublicSystemIncludePaths.Add(IncPath);

			string LibPath = Path.Combine(ModuleDirectory, "Deploy", "Unix", Target.Architecture.LinuxName, "lib");
			PublicAdditionalLibraries.Add(Path.Combine(LibPath, "oapv", "liboapv.a"));
		}
	}
}