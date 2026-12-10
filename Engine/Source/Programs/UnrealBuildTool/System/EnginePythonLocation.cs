// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Linq;
using EpicGames.Core;
using UnrealBuildBase;

namespace UnrealBuildTool
{
	/// <summary>
	/// Where the engine's checked-in Python lives, for tools (UBT modes, AutomationTool scripts) that need to run it.
	/// Follows the same rule as Python3Versions in Python3.Build.cs, PythonVersions.bat and python_versions.sh: the version is
	/// [Python3] Version= in the engine's Engine.ini hierarchy, else DEFAULT_(platform), else DEFAULT from
	/// Engine/Source/ThirdParty/Python3/PythonVersions.txt, and it lives in Engine/Binaries/ThirdParty/Python3/(DIR_version)/(platform),
	/// where a DIR_ of "." is the unversioned folder. Never build a Python3 path by hand: CheckPythonVersions.py fails a consumer that does.
	/// </summary>
	public static class EnginePythonLocation
	{
		/// <summary>
		/// Engine/Source/ThirdParty/Python3/PythonVersions.txt
		/// </summary>
		public static FileReference DataFile => FileReference.Combine(Unreal.EngineDirectory, "Source", "ThirdParty", "Python3", "PythonVersions.txt");

		/// <summary>
		/// The Python3 platform folder name for the machine this process runs on: Win64, WinArm64, Mac, Linux or LinuxArm64
		/// </summary>
		public static string HostPlatformName
		{
			get
			{
				UnrealTargetPlatform HostPlatform = BuildHostPlatform.Current.Platform;
				// the machine's architecture, not UnrealArch.Host (on Linux that is the default target architecture, x64)
				bool bArm64Host = System.Runtime.InteropServices.RuntimeInformation.OSArchitecture == System.Runtime.InteropServices.Architecture.Arm64;
				if (HostPlatform == UnrealTargetPlatform.Win64)
				{
					return bArm64Host ? "WinArm64" : "Win64";
				}
				if (HostPlatform == UnrealTargetPlatform.Linux)
				{
					return bArm64Host ? "LinuxArm64" : "Linux";
				}
				return HostPlatform.ToString();
			}
		}

		/// <summary>
		/// The engine's Python runtime folder for a Python3 platform folder name (Win64, WinArm64, Mac, Linux), at the given version
		/// or the one the rule above selects. Null when it can't be determined.
		/// </summary>
		/// <param name="PlatformName">Python3 platform folder name</param>
		/// <param name="Version">Major.minor to use instead of the selected version</param>
		public static DirectoryReference? GetBinaryDirectory(string PlatformName, string? Version = null)
		{
			DirectoryReference Python3Binaries = DirectoryReference.Combine(Unreal.EngineDirectory, "Binaries", "ThirdParty", "Python3");
			Dictionary<string, string>? Values = ReadDataFile();
			if (Values == null)
			{
				// An installed engine without the data file: use the only Python folder this platform has, or the newest
				return FindBinaryDirectoryWithoutDataFile(Python3Binaries, PlatformName);
			}

			if (String.IsNullOrEmpty(Version))
			{
				Version = GetConfiguredVersion(PlatformName);
			}
			if (String.IsNullOrEmpty(Version) && !Values.TryGetValue("DEFAULT_" + PlatformName, out Version))
			{
				Values.TryGetValue("DEFAULT", out Version);
			}
			if (String.IsNullOrEmpty(Version) || !Values.TryGetValue("DIR_" + Version, out string? Dir))
			{
				return null;
			}
			return (Dir == ".") ? DirectoryReference.Combine(Python3Binaries, PlatformName) : DirectoryReference.Combine(Python3Binaries, Dir, PlatformName);
		}

		/// <summary>
		/// The engine's Python interpreter for a Python3 platform folder name: python.exe on Windows, bin/python3 elsewhere.
		/// Null when the folder can't be determined; the file may not exist (e.g. the engine ships no Linux arm64 Python).
		/// </summary>
		/// <param name="PlatformName">Python3 platform folder name</param>
		/// <param name="Version">Major.minor to use instead of the selected version</param>
		public static FileReference? GetInterpreter(string PlatformName, string? Version = null)
		{
			DirectoryReference? BinaryDir = GetBinaryDirectory(PlatformName, Version);
			if (BinaryDir == null)
			{
				return null;
			}
			return PlatformName.StartsWith("Win", StringComparison.Ordinal) ? FileReference.Combine(BinaryDir, "python.exe") : FileReference.Combine(BinaryDir, "bin", "python3");
		}

		/// <summary>
		/// The engine's Python interpreter for the machine this process runs on. See GetInterpreter.
		/// </summary>
		public static FileReference? GetHostInterpreter()
		{
			return GetInterpreter(HostPlatformName);
		}

		static Dictionary<string, string>? ReadDataFile()
		{
			FileReference DataFilePath = DataFile;
			if (!FileReference.Exists(DataFilePath))
			{
				return null;
			}
			Dictionary<string, string> Values = new Dictionary<string, string>(StringComparer.Ordinal);
			foreach (string RawLine in FileReference.ReadAllLines(DataFilePath))
			{
				string Line = RawLine.Trim();
				int EqualsIndex = Line.IndexOf('=', StringComparison.Ordinal);
				if (Line.Length == 0 || Line.StartsWith('#') || EqualsIndex <= 0)
				{
					continue;
				}
				Values[Line.Substring(0, EqualsIndex)] = Line.Substring(EqualsIndex + 1);
			}
			return Values;
		}

		static string? GetConfiguredVersion(string PlatformName)
		{
			UnrealTargetPlatform? Platform = PlatformName switch
			{
				"Win64" or "WinArm64" => UnrealTargetPlatform.Win64,
				"Mac" => UnrealTargetPlatform.Mac,
				"Linux" => UnrealTargetPlatform.Linux,
				"LinuxArm64" => UnrealTargetPlatform.LinuxArm64,
				_ => null
			};
			if (Platform == null)
			{
				return null;
			}
			try
			{
				ConfigHierarchy EngineIni = ConfigCache.ReadHierarchy(ConfigHierarchyType.Engine, (DirectoryReference?)null, Platform.Value);
				if (EngineIni.GetString("Python3", "Version", out string Version) && !String.IsNullOrEmpty(Version))
				{
					return Version;
				}
			}
			catch (Exception)
			{
				// No config available (e.g. a tool running outside an engine tree): fall back to the data file's defaults
			}
			return null;
		}

		static DirectoryReference? FindBinaryDirectoryWithoutDataFile(DirectoryReference Python3Binaries, string PlatformName)
		{
			if (!DirectoryReference.Exists(Python3Binaries))
			{
				return null;
			}
			DirectoryReference Unversioned = DirectoryReference.Combine(Python3Binaries, PlatformName);
			List<(Version Version, DirectoryReference Dir)> Versioned = new List<(Version, DirectoryReference)>();
			foreach (DirectoryReference Sub in DirectoryReference.EnumerateDirectories(Python3Binaries))
			{
				if (System.Version.TryParse(Sub.GetDirectoryName(), out Version? Parsed) && DirectoryReference.Exists(DirectoryReference.Combine(Sub, PlatformName)))
				{
					Versioned.Add((Parsed, DirectoryReference.Combine(Sub, PlatformName)));
				}
			}
			if (Versioned.Count > 0)
			{
				return Versioned.OrderByDescending(x => x.Version).First().Dir;
			}
			return DirectoryReference.Exists(Unversioned) ? Unversioned : null;
		}
	}
}
