// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;
using System;
using System.IO;

public class HarfBuzz_VisionOS : HarfBuzz
{
	protected override string HarfBuzzVersion
	{
		get
		{
			return "harfbuzz-12.2.0";
		}
	}

	// Set to true to fall back to harfbuzz-2.4.0's lib-icu78 libs while still linking against ICU 78.
	// Currently false because HarfBuzz_VisionOS targets harfbuzz-12.2.0 directly.
	protected override bool UseICU78Libs
	{
		get
		{
			return false;
		}
	}

	// Libs live next to this .Build.cs, not under Engine/Source/ThirdParty.
	protected override string LibRootDirectory
	{
		get
		{
			return GetModuleDirectoryForSubClass(GetType()).FullName;
		}
	}

	// Drops the intermediate "HarfBuzz" segment that the base LibHarfBuzzRootPath adds, since libs live
	// directly under <this-extension>/harfbuzz-12.2.0/lib/.
	protected override string LibHarfBuzzRootPath
	{
		get
		{
			return Path.Combine(LibRootDirectory, HarfBuzzVersion, UseICU78Libs ? "lib-icu78" : "lib");
		}
	}

	public HarfBuzz_VisionOS(ReadOnlyTargetRules Target) : base(Target)
	{
		// HB 12.2.0 layout: lib/[Simulator/]{Debug|Release}/libharfbuzz.a
		string BuildTypeFolderName = (Target.Configuration == UnrealTargetConfiguration.Debug && Target.bDebugBuildsActuallyUseDebugCRT)
			? "Debug"
			: "Release";

		string SubPath = (Target.Architecture == UnrealArch.IOSSimulator)
			? Path.Combine("Simulator", BuildTypeFolderName)
			: BuildTypeFolderName;

		PublicAdditionalLibraries.Add(Path.Combine(LibHarfBuzzRootPath, SubPath, "libharfbuzz.a"));
	}
}
