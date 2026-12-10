// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;
using System;
using System.IO;

public class ICU : ModuleRules
{
	enum EICULinkType
	{
		None,
		Static,
		Dynamic
	}

	protected const string ICU53VersionString = "icu4c-53_1";
	protected const string ICU64VersionString = "icu4c-64_1";
	protected const string ICU78VersionString = "icu4c-78_1";

	protected virtual string ICUVersion
	{
		get
		{
			if (Target.IsInPlatformGroup(UnrealPlatformGroup.Windows))
			{
				return ICU78VersionString;
			}
			else if (Target.Platform == UnrealTargetPlatform.Mac ||
				Target.Platform == UnrealTargetPlatform.TVOS ||
				Target.IsInPlatformGroup(UnrealPlatformGroup.IOS))
			{
				return ICU78VersionString;
			}
			else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Android))
			{
				return ICU78VersionString;
			}
			else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Unix))
			{
				return ICU78VersionString;
			}

			return ICU53VersionString;
		}
	}

	// no longer needed, once subclasses remove overrides, remove this
	protected virtual string ICULibRootPath
	{
		get { return ""; }
	}

	protected virtual string ICUIncRootPath
	{
		get { return ModuleDirectory; }
	}

	protected virtual string PlatformName
	{
		get
		{
			if (Target.IsInPlatformGroup(UnrealPlatformGroup.Unix))
			{
				return "Unix";
			}
			else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Android))
			{
				return "Android";
			}
			else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Windows))
			{
				return "Win64";
			}
			else
			{
				// this works with platform extensions
				// @todo so delete the overrides and remove the PlatformName ?? "." stuff below
				return PlatformSubdirectoryName;
			}
		}
	}

	protected virtual string ICULibPath
	{
		get
		{
			switch (ICUVersion)
			{
				case ICU53VersionString: return Path.Combine(PlatformModuleDirectory, ICUVersion, PlatformName ?? ".");
				case ICU64VersionString: return Path.Combine(PlatformModuleDirectory, ICUVersion, "lib", PlatformName ?? ".");
				case ICU78VersionString: return Path.Combine(PlatformModuleDirectory, ICUVersion, "lib", PlatformName ?? ".");

				default: throw new ArgumentException("Invalid ICU version");
			}
		}
	}

	protected virtual bool UseDebugLibs
	{
		get { return Target.Configuration == UnrealTargetConfiguration.Debug && Target.bDebugBuildsActuallyUseDebugCRT; }
	}

	public ICU(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		// Note: If you change the version of ICU used for your platform, you may also need to update the ICU data staging code inside CopyBuildToStagingDirectory.Automation.cs

		bool bNeedsDlls = false;
		
		// @TODOICU: Once all platforms are on version 78, replace these defines with ICU native version macros
		if (ICUVersion == ICU64VersionString)
		{
			PublicDefinitions.Add("WITH_ICU_V64=1");
		}
		else if (ICUVersion == ICU78VersionString)
		{
			PublicDefinitions.Add("WITH_ICU_V78=1");
		}

		// Includes
		PublicSystemIncludePaths.Add(Path.Combine(ICUIncRootPath, ICUVersion, "include"));

		// Libs
		if (Target.IsInPlatformGroup(UnrealPlatformGroup.Windows))
		{
			string LibraryPath;
			if (ICUVersion == ICU78VersionString)
			{
				if (Target.WindowsPlatform.Compiler.IsClang() && Target.WindowsPlatform.Architecture != UnrealArch.Arm64)
				{
					LibraryPath = Path.Combine(ICULibPath, "Clang");
				}
				else
				{
					LibraryPath = Path.Combine(ICULibPath, Target.Architecture.WindowsLibDir);
				}
			}
			else
			{
				LibraryPath = Path.Combine(ICULibPath, "VS" + Target.WindowsPlatform.GetVisualStudioCompilerVersionName());

				if (Target.WindowsPlatform.Architecture == UnrealArch.Arm64)
				{
					LibraryPath = Path.Combine(LibraryPath, Target.Architecture.WindowsLibDir);
				}
				else if (Target.WindowsPlatform.Compiler.IsClang())
				{
					LibraryPath = Path.Combine(ICULibPath, "Clang");
				}
			}
			PublicAdditionalLibraries.Add(Path.Combine(LibraryPath, UseDebugLibs ? "Debug" : "Release", "icu.lib"));
		}
		else if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			if (ICUVersion == ICU78VersionString)
			{
				// ICU 78 layout: lib/Mac/{Debug|Release}/libicu.a
				PublicAdditionalLibraries.Add(Path.Combine(ICULibPath, UseDebugLibs ? "Debug" : "Release", "libicu.a"));
			}
			else
			{
				// ICU 64 legacy layout: lib/Mac/libicu{d}.a (debug suffix in filename, no config subdir)
				PublicAdditionalLibraries.Add(Path.Combine(ICULibPath, UseDebugLibs ? "libicud.a" : "libicu.a"));
			}
		}
		else if (Target.IsInPlatformGroup(UnrealPlatformGroup.IOS))
		{
			if (Target.Architecture != UnrealArch.IOSSimulator)
			{
				PublicAdditionalLibraries.Add(Path.Combine(ICULibPath, UseDebugLibs ? "Debug" : "Release", "libicu.a"));
			}
			else if (ICUVersion == ICU78VersionString)
			{
				// ICU 78 simulator layout: lib/<Plat>/Simulator/{Debug|Release}/libicu.a
				PublicAdditionalLibraries.Add(Path.Combine(ICULibPath, "Simulator", UseDebugLibs ? "Debug" : "Release", "libicu.a"));
			}
			else
			{
				// ICU 64 simulator legacy layout: lib/<Plat>/Simulator/libicu.a (no config subdir)
				PublicAdditionalLibraries.Add(Path.Combine(ICULibPath, "Simulator", "libicu.a"));
			}
		}
		else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Android))
		{
			string ICULibName = "libicu.a";
			string ICULibFolder = UseDebugLibs ? "Debug" : "Release";

			// filtered out in the toolchain
			PublicAdditionalLibraries.Add(Path.Combine(ICULibPath, "ARM64", ICULibFolder, ICULibName));
			PublicAdditionalLibraries.Add(Path.Combine(ICULibPath, "x64", ICULibFolder, ICULibName));
		}
		else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Unix))
		{
			if (ICUVersion == ICU78VersionString)
			{
				// ICU 78 layout: <linuxname>/<Release|Debug>/libicu.a
				PublicAdditionalLibraries.Add(Path.Combine(ICULibPath, Target.Architecture.LinuxName, UseDebugLibs ? "Debug" : "Release", "libicu.a"));
			}
			else
			{
				string ICULibName = UseDebugLibs ? "libicud_fPIC.a" : "libicu_fPIC.a";
				PublicAdditionalLibraries.Add(Path.Combine(ICULibPath, Target.Architecture.LinuxName, ICULibName));
			}
		}

		// DLL Definitions
		if (bNeedsDlls)
		{
			PublicDefinitions.Add("NEEDS_ICU_DLLS=1");
		}
		else
		{
			PublicDefinitions.Add("NEEDS_ICU_DLLS=0");
			PublicDefinitions.Add("U_STATIC_IMPLEMENTATION"); // Necessary for linking to ICU statically.
		}

		// Common Definitions
		PublicDefinitions.Add("U_USING_ICU_NAMESPACE=0"); // Disables a using declaration for namespace "icu".
		PublicDefinitions.Add("UNISTR_FROM_CHAR_EXPLICIT=explicit"); // Makes UnicodeString constructors for ICU character types explicit.
		PublicDefinitions.Add("UNISTR_FROM_STRING_EXPLICIT=explicit"); // Makes UnicodeString constructors for "char"/ICU string types explicit.
		PublicDefinitions.Add("UCONFIG_NO_TRANSLITERATION=1"); // Disables declarations and compilation of unused ICU transliteration functionality.
	}
}
