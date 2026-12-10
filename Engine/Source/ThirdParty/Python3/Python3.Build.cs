// Copyright Epic Games, Inc. All Rights Reserved.
using System;
using System.IO;
using System.Diagnostics;
using System.Collections.Generic;
using EpicGames.Core;
using UnrealBuildTool;

public class Python3 : ModuleRules
{
	public Python3(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		// Changing the checked-in Python versions or defaults has to rebuild everything that uses Python
		ExternalDependencies.Add(Python3Versions.GetDataFile(Target));

		// if the target doesn't want python support, disable it in C++ via define and do nothing else
		// we could check this at a higher level and not even include this module, but the code is already setup to
		// disable Python support via this module
		if (!Target.bCompilePython)
		{
			PublicDefinitions.Add("WITH_PYTHON=0");
			return;
		}

		var EngineDir = Path.GetFullPath(Target.RelativeEnginePath);

		PythonSDKPaths PythonSDK = null;

		if (Target.Platform == UnrealTargetPlatform.Win64 || Target.Platform == UnrealTargetPlatform.Mac || Target.Platform == UnrealTargetPlatform.Linux)
		{
			// Check if an explicit version of Python was set by the user before using the auto-detection logic. This allow building the engine against
			// a user specified Python SDK. WARNING: Ensure to specify a 64-bit version of Python, especially on Windows where the 32-bit version is still available.
			var PythonRoot = System.Environment.GetEnvironmentVariable("UE_PYTHON_DIR");
			if (PythonRoot != null)
			{
				PythonSDK = DiscoverPythonSDK(PythonRoot);
				if (!PythonSDK.IsValid())
				{
					PythonSDK = null;
				}
			}
		}

		// Perform auto-detection to try and find the Python SDK
		if (PythonSDK == null)
		{
			// Get a list of installed Python SDKs from a set of known installation paths and use the first valid one in the returned list. By default, the first SDK in the returned
			// list is the one shipped with the engine. Note: It is preferred to set UE_PYTHON_DIR environment variable to use a custom version of Python.
			var PotentialSDKs = GetPotentialPythonSDKs(Target);
			foreach (var PotentialSDK in PotentialSDKs)
			{
				if (PotentialSDK.IsValid())
				{
					PythonSDK = PotentialSDK;
					break;
				}
			}
		}

		if (PythonSDK == null)
		{
			PublicDefinitions.Add("WITH_PYTHON=0");
			Console.WriteLine("Python SDK not found");
		}
		else
		{
			// If the Python install we're using is within the Engine directory, make the path relative so that it's portable
			string EngineRelativePythonRoot = PythonSDK.PythonRoot;
			var IsEnginePython = EngineRelativePythonRoot.StartsWith(EngineDir);
			if (IsEnginePython)
			{
				// Strip the Engine directory and then combine the path with the placeholder to ensure the path is delimited correctly
				EngineRelativePythonRoot = EngineRelativePythonRoot.Remove(0, EngineDir.Length);
				foreach(string FileName in Directory.EnumerateFiles(PythonSDK.PythonRoot, "*", SearchOption.AllDirectories))
				{
					if(!FileName.EndsWith(".pyc", System.StringComparison.OrdinalIgnoreCase))
					{
						RuntimeDependencies.Add(FileName);
					}
				}
				EngineRelativePythonRoot = Path.Combine("{ENGINE_DIR}", EngineRelativePythonRoot); // Can't use $(EngineDir) as the placeholder here as UBT is eating it

				// The version data and its helpers, so tools in an installed or staged engine find this Python the same way the
				// source tree does (UBT's EnginePythonLocation, PythonVersions.bat, python_versions.sh) rather than by a hard-coded folder
				RuntimeDependencies.Add("$(EngineDir)/Source/ThirdParty/Python3/PythonVersions.txt", StagedFileType.NonUFS);
				RuntimeDependencies.Add("$(EngineDir)/Source/ThirdParty/Python3/PythonVersions.bat", StagedFileType.NonUFS);
				RuntimeDependencies.Add("$(EngineDir)/Source/ThirdParty/Python3/python_versions.sh", StagedFileType.NonUFS);
			}

			PublicDefinitions.Add("WITH_PYTHON=1");
			PublicDefinitions.Add(string.Format("UE_PYTHON_DIR=\"{0}\"", EngineRelativePythonRoot.Replace('\\', '/')));

			// Some versions of Python need this define set when building on MSVC
			if (Target.Platform == UnrealTargetPlatform.Win64)
			{
				PublicDefinitions.Add("HAVE_ROUND=1");
			}

			PublicSystemIncludePaths.AddRange(PythonSDK.PythonIncludePaths);
			PublicAdditionalLibraries.AddRange(PythonSDK.PythonLibs);
			AppendPythonRuntimeDependencies(Target, IsEnginePython);
		}
	}

	/// <summary>
	/// Returns a list of existing PythonSDK by scanning a set of known paths for the specified target. By default, the
	/// function puts the Python SDK shipped with the engine first (as the preferred SDK). If a user wants to build against
	/// another Python SDK, the list below can be manually modified. The preferred way to override the Python SDK would be
	/// to set the UE_PYTHON_DIR environment variable though it might be move convenient for some users to auto-discover
	/// from a common install path. Ensure to install, link and use the 64-bit version of Python with Unreal Engine.
	/// </summary>
	/// <param name="Target"></param>
	/// <returns>
	/// The list of potential SDKs. The first valid one in the list is going to be used. This is typically the one
	/// shipped with the engine.
	/// </returns>
	private List<PythonSDKPaths> GetPotentialPythonSDKs(ReadOnlyTargetRules Target)
	{
		// The Python SDK shipped with the Engine, at the version PythonVersions.txt selects for this platform.
		var Python = Python3Versions.Select(Target);

		var PotentialSDKs = new List<PythonSDKPaths>();

		// todo: This isn't correct for cross-compilation, we need to consider the host platform too
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PotentialSDKs.AddRange(
				new PythonSDKPaths[] {
					new PythonSDKPaths(Python.BinaryDir, new List<string>() { Path.Combine(Python.SourceDir, "include") }, new List<string>() { Python.WindowsImportLib }),

					// If you uncomment/add a discovery path here, ensure to discover the 64-bit version of Python. As of Python 3.9.7, the 32-bit version still available on Windows (and will crash the engine if used). To avoid editing this file, use UE_PYTHON_DIR environment variable.
					//DiscoverPythonSDK("C:/Program Files/Python313"),
					//DiscoverPythonSDK("C:/Python313"),
				}
			);
		}
		else if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			PotentialSDKs.AddRange(
				new PythonSDKPaths[] {
					new PythonSDKPaths(
						Python.BinaryDir,
						new List<string>() {
							Path.Combine(Python.SourceDir, "include")
						},
						new List<string>() {
							Python.MacDylib
						}),
				}
			);
		}
		else if (Target.IsInPlatformGroup(UnrealPlatformGroup.Unix))
		{
			if (Target.Architecture == UnrealArch.X64)
			{
				PotentialSDKs.AddRange(
					new PythonSDKPaths[] {
						new PythonSDKPaths(
							Python.BinaryDir,
							new List<string>() {
								Path.Combine(Python.SourceDir, "include")
							},
							new List<string>() { Python.LinuxStaticLib }),
				});
				PublicSystemLibraries.Add("util");	// part of libc
			}
		}
		
		return PotentialSDKs;
	}
	
	private void AppendPythonRuntimeDependencies(ReadOnlyTargetRules Target, bool IsEnginePython)
	{
		var Python = Python3Versions.Select(Target);

		if (Target.Platform == UnrealTargetPlatform.Linux && IsEnginePython)
		{
			RuntimeDependencies.Add(Python.LinuxSharedLib + ".1.0");
		}

		// Copy python dll alongside the target in monolithic builds. We statically link a python stub that triggers the dll
		// load at global startup, before the paths are configured to find this dll in its native location. By copying it alongside
		// the executable we can guarantee it will be found and loaded
		if (Target.Platform == UnrealTargetPlatform.Win64 && IsEnginePython && (Target.LinkType == TargetLinkType.Monolithic || Target.bMergeModules))
		{
			if (Target.Architecture == UnrealArch.Arm64)
			{
				RuntimeDependencies.Add("$(TargetOutputDir)/arm64/" + Python.WindowsDll, Path.Combine(Python.BinaryDir, Python.WindowsDll), StagedFileType.NonUFS);
			}
			else
			{
				RuntimeDependencies.Add("$(TargetOutputDir)/" + Python.WindowsDll, Path.Combine(Python.BinaryDir, Python.WindowsDll), StagedFileType.NonUFS);
			}
		}
	}

	private PythonSDKPaths DiscoverPythonSDK(string InPythonRoot)
	{
		string PythonRoot = InPythonRoot;
		List<string> PythonIncludePaths = null;
		List<string> PythonLibs = null;

		// Work out the include path
		if (PythonRoot != null)
		{
			var PythonIncludePath = Path.Combine(PythonRoot, "include");
			if (Target.Platform == UnrealTargetPlatform.Mac)
			{
				// On Mac the actual headers are inside a "pythonxy" directory, where x and y are the version number
				if (Directory.Exists(PythonIncludePath))
				{
					string[] MatchingIncludePaths = Directory.GetDirectories(PythonIncludePath, "python*");
					if (MatchingIncludePaths.Length > 0)
					{
						PythonIncludePath = Path.Combine(PythonIncludePath, Path.GetFileName(MatchingIncludePaths[0]));
					}
				}
			}
			if (Directory.Exists(PythonIncludePath))
			{
				PythonIncludePaths = new List<string> { PythonIncludePath };
			}
			else
			{
				PythonRoot = null;
			}
		}

		// Work out the lib path
		if (PythonRoot != null)
		{
			// A user-provided SDK is expected to match the version PythonVersions.txt selects for this platform
			var Python = Python3Versions.Select(Target);
			string LibFolder = null;
			string LibNamePattern = null;
			if (Target.Platform == UnrealTargetPlatform.Win64)
			{
				LibFolder = "libs";
				LibNamePattern = Path.GetFileName(Python.WindowsImportLib);
			}
			else if (Target.Platform == UnrealTargetPlatform.Mac)
			{
				LibFolder = "lib";
				LibNamePattern = Path.GetFileName(Python.MacDylib);
			}
			else if (Target.Platform == UnrealTargetPlatform.Linux)
			{
				LibFolder = "lib";
				LibNamePattern = Path.GetFileName(Python.LinuxSharedLib);
			}

			if (LibFolder != null && LibNamePattern != null)
			{
				var PythonLibPath = Path.Combine(PythonRoot, LibFolder);

				if (Directory.Exists(PythonLibPath))
				{
					string[] MatchingLibFiles = Directory.GetFiles(PythonLibPath, LibNamePattern);
					if (MatchingLibFiles.Length > 0)
					{
						PythonLibs = new List<string>();
						foreach (var MatchingLibFile in MatchingLibFiles)
						{
							PythonLibs.Add(MatchingLibFile);
						}
					}
				}
			}

			if (PythonLibs == null)
			{
				PythonRoot = null;
			}
		}

		return new PythonSDKPaths(PythonRoot, PythonIncludePaths, PythonLibs);
	}

	private class PythonSDKPaths
	{
		public PythonSDKPaths(string InPythonRoot, List<string> InPythonIncludePaths, List<string> InPythonLibs)
		{
			PythonRoot = InPythonRoot;
			PythonIncludePaths = InPythonIncludePaths;
			PythonLibs = InPythonLibs;
		}

		public bool IsValid()
		{
			return PythonRoot != null && Directory.Exists(PythonRoot);
		}

		public string PythonRoot;
		public List<string> PythonIncludePaths;
		public List<string> PythonLibs;
	};
}

/// <summary>
/// The Python versions checked into the engine, read from PythonVersions.txt next to this file. Other modules and the
/// build scripts get Python paths from here (PythonVersions.bat and python_versions.sh follow the same rule), so the
/// version and its location are written down in one place. CheckPythonVersions.py checks they agree with the tree.
/// </summary>
public static class Python3Versions
{
	/// <summary>One version of Python for one platform: where it lives and what its files are called.</summary>
	public sealed class Selection
	{
		/// <summary>Major.minor, e.g. "3.13"</summary>
		public string Version;
		/// <summary>Version without the dot, e.g. "313"</summary>
		public string Tag;
		/// <summary>Folder under Python3 that holds the platform folder; "." is the unversioned folder</summary>
		public string Dir;
		/// <summary>"versioned" (engine code links python3XY) or "stable" (engine code links python3)</summary>
		public string Abi;
		/// <summary>Win64, WinArm64, Mac or Linux</summary>
		public string Platform;
		/// <summary>Engine/Binaries/ThirdParty/Python3/[Dir/]Platform: the runtime</summary>
		public string BinaryDir;
		/// <summary>Engine/Source/ThirdParty/Python3/[Dir/]Platform: headers and libraries</summary>
		public string SourceDir;

		public bool bStableAbi => Abi == "stable";
		public string WindowsImportLib => Path.Combine(SourceDir, "libs", "python" + Tag + ".lib");
		public string WindowsStableImportLib => Path.Combine(SourceDir, "libs", "python3.lib");
		public string WindowsDll => "python" + Tag + ".dll";
		public string MacDylib => Path.Combine(BinaryDir, "lib", "libpython" + Version + ".dylib");
		public string LinuxStaticLib => Path.Combine(SourceDir, "lib", "libpython" + Version + ".a");
		public string LinuxSharedLib => Path.Combine(BinaryDir, "lib", "libpython" + Version + ".so");
		public string UnixExecutableName => "python" + Version;
	}

	public static string GetDataFile(ReadOnlyTargetRules Target)
	{
		return Path.Combine(Path.GetFullPath(Target.RelativeEnginePath), "Source", "ThirdParty", "Python3", "PythonVersions.txt");
	}

	/// <summary>The Python3 platform folder name for a target: Win64, WinArm64, Mac, or the Unix platform name</summary>
	public static string GetPlatformName(ReadOnlyTargetRules Target)
	{
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			return (Target.Architecture == UnrealArch.Arm64) ? "WinArm64" : "Win64";
		}
		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			return "Mac";
		}
		return Target.Platform.ToString();
	}

	/// <summary>
	/// Selects the Python version for a target: the given version, else [Python3] Version= in the engine's Engine.ini
	/// hierarchy, else DEFAULT_[platform], else DEFAULT from PythonVersions.txt.
	/// </summary>
	public static Selection Select(ReadOnlyTargetRules Target, string Version = null)
	{
		string DataFile = GetDataFile(Target);
		if (!File.Exists(DataFile))
		{
			throw new BuildException("Python versions file '{0}' is missing.", DataFile);
		}

		Dictionary<string, string> Values = new Dictionary<string, string>();
		foreach (string RawLine in File.ReadAllLines(DataFile))
		{
			string Line = RawLine.Trim();
			int EqualsIndex = Line.IndexOf('=');
			if (Line.Length == 0 || Line.StartsWith("#") || EqualsIndex <= 0)
			{
				continue;
			}
			Values[Line.Substring(0, EqualsIndex)] = Line.Substring(EqualsIndex + 1);
		}

		string Platform = GetPlatformName(Target);
		if (String.IsNullOrEmpty(Version))
		{
			ConfigHierarchy EngineIni = ConfigCache.ReadHierarchy(ConfigHierarchyType.Engine, (DirectoryReference)null, Target.Platform);
			EngineIni.GetString("Python3", "Version", out Version);
		}
		if (String.IsNullOrEmpty(Version) && !Values.TryGetValue("DEFAULT_" + Platform, out Version))
		{
			Values.TryGetValue("DEFAULT", out Version);
		}

		string Dir;
		if (String.IsNullOrEmpty(Version) || !Values.TryGetValue("DIR_" + Version, out Dir))
		{
			throw new BuildException("Python '{0}' isn't listed in '{1}'. Add a DIR_{0} line first.", Version, DataFile);
		}
		string Abi;
		if (!Values.TryGetValue("ABI_" + Version, out Abi))
		{
			Abi = "versioned";
		}

		string EngineDir = Path.GetFullPath(Target.RelativeEnginePath);
		string SubDir = (Dir == ".") ? Platform : Path.Combine(Dir, Platform);

		Selection Result = new Selection();
		Result.Version = Version;
		Result.Tag = Version.Replace(".", "");
		Result.Dir = Dir;
		Result.Abi = Abi;
		Result.Platform = Platform;
		Result.BinaryDir = Path.Combine(EngineDir, "Binaries", "ThirdParty", "Python3", SubDir);
		Result.SourceDir = Path.Combine(EngineDir, "Source", "ThirdParty", "Python3", SubDir);
		return Result;
	}
}
