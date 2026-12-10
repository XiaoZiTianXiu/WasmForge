// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#nullable enable
using System;
using System.Collections.Generic;
using System.Collections.Immutable;
using System.IO;
using System.Linq;
using AutomationTool;
using EpicGames.Core;
using UnrealBuildBase;
using Microsoft.Extensions.Logging;

using static AutomationTool.CommandUtils;

class CheckCsprojDotNetVersion : BuildCommand
{
	/// <summary>Canonical .NET TFMs in MSBuild's lowercase form</summary>
	private static readonly HashSet<string> KnownFrameworks = [
		"net45",
		"net462",
		"net48",
		"net5.0",
		"net6.0",
		"net7.0",
		"net8.0",
		"net9.0",
		"net10.0",
		"netcoreapp2.0",
		"netcoreapp2.1",
		"netcoreapp3.1",
		"netcoreapp6",
		"netstandard2.0",
	];

	/// <summary>Warns for any csproj under the engine that targets a TFM not in -TargetVersion</summary>
	public override void ExecuteBuild()
	{
		string? DesiredTargetVersionParam = ParseParamValue("TargetVersion", null);
		if (string.IsNullOrEmpty(DesiredTargetVersionParam))
		{
			throw new AutomationException("-TargetVersion was not specified.");
		}

		HashSet<string> AllowedFrameworks = [];
		foreach (string Token in DesiredTargetVersionParam.Split('+', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries))
		{
			if (KnownFrameworks.Contains(Token))
			{
				AllowedFrameworks.Add(Token);
			}
			else
			{
				Logger.LogWarning("Ignoring -TargetVersion entry '{Token}' - not a recognized .NET TFM (case-sensitive). Known: {Known}",
					Token,
					string.Join(", ", KnownFrameworks.Order(StringComparer.Ordinal)));
			}
		}

		if (AllowedFrameworks.Count == 0)
		{
			throw new AutomationException("No valid -TargetVersion entries were specified. Known frameworks: {0}",
				string.Join(", ", KnownFrameworks.Order(StringComparer.Ordinal)));
		}

		Logger.LogInformation("Scanning for all csproj's...");
		DirectoryReference EngineDir = Unreal.EngineDirectory;

		IReadOnlyDictionary<string, string> EmptyGlobalProperties = ImmutableDictionary<string, string>.Empty;
		string AllowedDisplay = string.Join("/", AllowedFrameworks.Order(StringComparer.Ordinal));

		foreach (FileReference CsProj in DirectoryReference.EnumerateFiles(EngineDir, "*.csproj", SearchOption.AllDirectories))
		{
			if (ShouldSkip(CsProj, EngineDir))
			{
				continue;
			}

			if (!DotnetProjectInfo.TryRead(CsProj, EmptyGlobalProperties, out DotnetProjectInfo? Info))
			{
				Logger.LogInformation("Could not evaluate {CsProj} via MSBuild; skipping.", CsProj);
				continue;
			}

			List<string> TargetedFrameworks = CollectEvaluatedFrameworks(Info);
			if (TargetedFrameworks.Count == 0)
			{
				Logger.LogInformation("No TargetFramework, TargetFrameworks, or TargetFrameworkVersion found for project {CsProj}.", CsProj);
				continue;
			}

			List<string> OffList = [.. TargetedFrameworks.Where(f => !AllowedFrameworks.Contains(f))];
			if (OffList.Count > 0)
			{
				Logger.LogWarning("Targeted Framework version for project: {CsProj} was not in {Allowed}! Targeted Version(s): {Targeted}",
					CsProj,
					AllowedDisplay,
					string.Join("/", OffList));
			}
		}
	}

	/// <summary>True for projects intentionally excluded from the scan (vendored, generated, or per-VS samples)</summary>
	/// <param name="CsProj">The csproj being considered</param>
	/// <param name="EngineDir">Engine root, used as the anchor for path-component checks</param>
	/// <returns>True to skip the project</returns>
	private static bool ShouldSkip(FileReference CsProj, DirectoryReference EngineDir)
	{
		if (CsProj.ContainsName("ThirdParty", EngineDir) ||
			CsProj.ContainsName("UnrealVS", EngineDir) ||
			CsProj.ContainsName("DatasmithRevitExporter", EngineDir) ||
			CsProj.ContainsName("DatasmithNavisworksExporter", EngineDir) ||
			CsProj.ContainsName("CSVTools", EngineDir))
		{
			return true;
		}

		if (CsProj.GetFileNameWithoutExtension().Contains("_mono", StringComparison.OrdinalIgnoreCase))
		{
			return true;
		}

		string FileName = CsProj.GetFileName();
		return (CsProj.ContainsName("UE4TemplateProject", EngineDir) && FileName == "ProjectTemplate.csproj")
			|| (CsProj.ContainsName("CustomActions", EngineDir) && FileName == "InstallerCustomActions.csproj");
	}

	/// <summary>Distinct TFMs from a project's evaluated TargetFrameworks/TargetFramework/TargetFrameworkVersion, with any platform suffixes stripped</summary>
	/// <param name="Info">MSBuild-evaluated project</param>
	/// <returns>Canonical TFM strings, or empty if none declared</returns>
	private static List<string> CollectEvaluatedFrameworks(DotnetProjectInfo Info)
	{
		IEnumerable<string> Raw;
		if (Info.Properties.TryGetValue("TargetFrameworks", out string? Plural) && !string.IsNullOrWhiteSpace(Plural))
		{
			Raw = Plural.Split(';', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries);
		}
		else if (Info.Properties.TryGetValue("TargetFramework", out string? Singular) && !string.IsNullOrWhiteSpace(Singular))
		{
			Raw = [Singular];
		}
		else if (Info.Properties.TryGetValue("TargetFrameworkVersion", out string? Version) && !string.IsNullOrWhiteSpace(Version))
		{
			Raw = [ConvertClassicVersionToTfm(Version)];
		}
		else
		{
			return [];
		}

		return [.. Raw.Select(StripPlatformSuffix).Distinct(StringComparer.Ordinal)];
	}

	/// <summary>Drops the platform suffix from a TFM (e.g. "net8.0-windows" -> "net8.0")</summary>
	/// <param name="Tfm">Target framework moniker, possibly platform-qualified</param>
	/// <returns>The TFM without its platform suffix</returns>
	private static string StripPlatformSuffix(string Tfm)
	{
		int Dash = Tfm.IndexOf('-');
		return Dash < 0 ? Tfm : Tfm[..Dash];
	}

	/// <summary>Converts a classic TargetFrameworkVersion (e.g. "v4.6.2") to its TFM form ("net462")</summary>
	/// <param name="Version">Value of TargetFrameworkVersion, with or without leading "v"</param>
	/// <returns>The equivalent TFM string</returns>
	private static string ConvertClassicVersionToTfm(string Version)
	{
		if (Version.StartsWith("v", StringComparison.OrdinalIgnoreCase))
		{
			Version = Version[1..];
		}
		return "net" + Version.Replace(".", "");
	}
}
