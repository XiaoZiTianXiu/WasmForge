// Copyright Epic Games, Inc. All Rights Reserved.
using UnrealBuildTool;
using System;
using System.IO;

public class HarfBuzz : ModuleRules
{
	protected virtual string HarfBuzzVersion {
		get
		{
			if (Target.IsInPlatformGroup(UnrealPlatformGroup.Windows))
			{
				return "harfbuzz-12.2.0";
			}
			else if (Target.Platform == UnrealTargetPlatform.Mac ||
				Target.Platform == UnrealTargetPlatform.IOS ||
				Target.Platform == UnrealTargetPlatform.TVOS)
			{
				return "harfbuzz-12.2.0";
			}
			else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Android))
			{
				return "harfbuzz-12.2.0";
			}
			else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Unix))
			{
				return "harfbuzz-12.2.0";
			}

			return "harfbuzz-1.2.4";
		}
	}

	// Mirrors ICU.Build.cs platform routing. Returns true when the platform is
	// linked against ICU 78, which requires HarfBuzz libs compiled against ICU 78
	// headers (lib-icu78/ directory). Returns false to use the original ICU 64
	// libs (lib/ directory). 	//
	// IMPORTANT: lib-icu78 is a harfbuzz-2.4.0-only layout. Newer HarfBuzz
	// versions shouldn't need to support multiple versions of ICU, so this always returns false for
	// any version other than 2.4.0.
	// @TODOHarfBuzz: Remove once ICU 78 upgrade is complete 
	protected virtual bool UseICU78Libs
	{
		get
		{
			if (HarfBuzzVersion != "harfbuzz-2.4.0")
			{
				return false;
			}

			if (Target.IsInPlatformGroup(UnrealPlatformGroup.Windows))
			{
				return false;
			}
			else if (Target.Platform == UnrealTargetPlatform.Mac ||
				Target.Platform == UnrealTargetPlatform.TVOS ||
				Target.IsInPlatformGroup(UnrealPlatformGroup.IOS))
			{
				return false;
			}
			else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Android))
			{
				return false;
			}
			else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Unix))
			{
				return false;
			}

			return false;
		}
	}

	protected virtual string IncRootDirectory { get { return Target.UEThirdPartySourceDirectory; } }
	protected virtual string LibRootDirectory { get { return Target.UEThirdPartySourceDirectory; } }

	protected virtual string IncHarfBuzzRootPath { get { return Path.Combine(IncRootDirectory, "HarfBuzz", HarfBuzzVersion, "src"); } }
	protected virtual string LibHarfBuzzRootPath
	{
		get
		{
			string LibPath = Path.Combine(LibRootDirectory, "HarfBuzz", HarfBuzzVersion);
			// @TODOHarfBuzz: Remove after HB is upgraded and the lib directory split is no longer necessary
			if (HarfBuzzVersion == "harfbuzz-2.4.0")
			{
				LibPath = Path.Combine(LibPath, UseICU78Libs ? "lib-icu78" : "lib");
			}
			else if (HarfBuzzVersion == "harfbuzz-12.2.0")
			{
				LibPath = Path.Combine(LibPath, "lib");
			}
			return LibPath;
		}
	}

	public HarfBuzz(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		// Can't be used without our dependencies
		if (!Target.bCompileFreeType || !Target.bCompileICU)
		{
			PublicDefinitions.Add("WITH_HARFBUZZ=0");
			return;
		}

		if (HarfBuzzVersion == "harfbuzz-2.4.0")
		{
			PublicDefinitions.Add("WITH_HARFBUZZ_V24=1"); // TODO: Remove this once everything is using HarfBuzz 2.4.0
			PublicDefinitions.Add("WITH_HARFBUZZ=1");
		}
		else if (HarfBuzzVersion == "harfbuzz-12.2.0")
		{
			PublicDefinitions.Add("WITH_HARFBUZZ_V1220=1");
			PublicDefinitions.Add("WITH_HARFBUZZ_V24=1"); // HB 12 is API-compatible with the 2.4.0 surface UE uses; remove once V24 gating is migrated.
			PublicDefinitions.Add("WITH_HARFBUZZ=1");
		}
		else
		{
			PublicDefinitions.Add("WITH_HARFBUZZ=0");
		}
		string HarfBuzzPlatform = Target.IsInPlatformGroup(UnrealPlatformGroup.Windows) ? "Win64" : Target.Platform.ToString();
		string HarfBuzzLibPath = Path.Combine(LibHarfBuzzRootPath, HarfBuzzPlatform);
 		string BuildTypeFolderName = (Target.Configuration == UnrealTargetConfiguration.Debug && Target.bDebugBuildsActuallyUseDebugCRT)
 				? "Debug"
 				: "Release" /*"RelWithDebInfo"*/;
		string LibPath;

		// Includes
		PublicSystemIncludePaths.Add(IncHarfBuzzRootPath);

		// Libs
		if (Target.IsInPlatformGroup(UnrealPlatformGroup.Windows))
		{
			if (HarfBuzzVersion == "harfbuzz-12.2.0")
			{
				// HB 12.2.0 layout: lib/Win64/{x64|arm64}/{Config}/harfbuzz.lib
				LibPath = Path.Combine(HarfBuzzLibPath, Target.Architecture.WindowsLibDir);
			}
			else if (UseICU78Libs)
			{
				// BuildCMakeLib layout: lib-icu78/Win64/{x64|arm64}/{Config}/harfbuzz.lib
				LibPath = Path.Combine(HarfBuzzLibPath, Target.Architecture.WindowsLibDir);
			}
			else
			{
				// Legacy layout: lib/Win64/VS{version}/{Config}/harfbuzz.lib
				LibPath = Path.Combine(HarfBuzzLibPath, "VS" + Target.WindowsPlatform.GetVisualStudioCompilerVersionName());

				if (Target.WindowsPlatform.Architecture == UnrealArch.Arm64)
				{
					LibPath = Path.Combine(LibPath, Target.Architecture.WindowsLibDir);
				}
			}

			PublicAdditionalLibraries.Add(Path.Combine(LibPath, BuildTypeFolderName, "harfbuzz.lib"));
		}
		else if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			if (HarfBuzzVersion == "harfbuzz-12.2.0" || UseICU78Libs)
			{
				// HB 12.2.0 and HB 2.4.0 lib-icu78 share layout: lib(-icu78)/Mac/{Debug|Release}/libharfbuzz.a
				PublicAdditionalLibraries.Add(Path.Combine(HarfBuzzLibPath, BuildTypeFolderName, "libharfbuzz.a"));
			}
			else
			{
				// HB 2.4.0 legacy layout: lib/Mac/libharfbuzz{d}.a (debug suffix in filename, no config subdir)
				LibPath = Target.Configuration == UnrealTargetConfiguration.Debug && Target.bDebugBuildsActuallyUseDebugCRT
					? "libharfbuzzd.a"
					: "libharfbuzz.a";
				PublicAdditionalLibraries.Add(Path.Combine(HarfBuzzLibPath, LibPath));
			}
		}
		else if (Target.Platform == UnrealTargetPlatform.IOS || Target.Platform == UnrealTargetPlatform.TVOS)
		{
			if (HarfBuzzVersion == "harfbuzz-12.2.0" || UseICU78Libs)
			{
				// HB 12.2.0 and HB 2.4.0 lib-icu78 share layout: lib(-icu78)/<Plat>/[Simulator/]{Debug|Release}/libharfbuzz.a
				string SubPath = (Target.Architecture == UnrealArch.IOSSimulator)
					? Path.Combine("Simulator", BuildTypeFolderName)
					: BuildTypeFolderName;
				PublicAdditionalLibraries.Add(Path.Combine(HarfBuzzLibPath, SubPath, "libharfbuzz.a"));
			}
			else
			{
				// HB 2.4.0 legacy: lib/IOS/{Config}/libharfbuzz.a or lib/IOS/Simulator/libharfbuzz.a (Simulator has no Debug/Release subdir)
				if (Target.Architecture == UnrealArch.IOSSimulator)
				{
					BuildTypeFolderName = "Simulator";
				}
				PublicAdditionalLibraries.Add(Path.Combine(HarfBuzzLibPath, BuildTypeFolderName, "libharfbuzz.a"));
			}
		}
		else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Android))
		{
			// filtered out in the toolchain
			LibPath = Path.Combine(BuildTypeFolderName, "libharfbuzz.a");
			PublicAdditionalLibraries.Add(Path.Combine(LibHarfBuzzRootPath, "Android", "ARM64", LibPath));
			PublicAdditionalLibraries.Add(Path.Combine(LibHarfBuzzRootPath, "Android", "x64", LibPath));
		}
		else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Unix))
		{
			if (Target.Type == TargetType.Server)
			{
				string Err = string.Format("{0} dedicated server is made to depend on {1}. We want to avoid this, please correct module dependencies.", Target.Platform.ToString(), this.ToString());
				System.Console.WriteLine(Err);
				throw new BuildException(Err);
			}

			if (HarfBuzzVersion == "harfbuzz-12.2.0" || UseICU78Libs)
			{
				// HB 12.2.0 and HB 2.4.0 lib-icu78 share the same layout: lib/Unix/<linuxname>/{Debug|Release}/libharfbuzz.a
				PublicAdditionalLibraries.Add(Path.Combine(LibHarfBuzzRootPath, "Unix", Target.Architecture.LinuxName, BuildTypeFolderName, "libharfbuzz.a"));
			}
			else
			{
				// HB 2.4.0 legacy layout: lib/Unix/<linuxname>/libharfbuzz{d}_fPIC.a
				LibPath = Target.Configuration == UnrealTargetConfiguration.Debug && Target.bDebugBuildsActuallyUseDebugCRT ? "libharfbuzzd_fPIC.a" : "libharfbuzz_fPIC.a";
				PublicAdditionalLibraries.Add(Path.Combine(LibHarfBuzzRootPath, "Unix", Target.Architecture.LinuxName, LibPath));
			}
		}
	}
}
