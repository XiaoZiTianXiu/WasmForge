// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using EpicGames.Core;
using EpicGames.UHT.Serialization;
using Microsoft.Extensions.Logging;
using UnrealBuildTool.Serialization;

namespace UnrealBuildTool.Manifests;

/// <summary>
/// Reading and writing <see cref="NativeClassManifest"/> in its on-disk .uclasses text form.
/// </summary>
static class NativeClassManifestJsonSerialization
{
	/// <summary>
	/// Indented output, so a .uclasses file stays readable when inspected by hand. Separate from
	/// the shared context's options, which the other manifests write compact.
	/// </summary>
	static readonly UnrealBuildToolJsonSerializerContext s_indentedContext = new(new JsonSerializerOptions { WriteIndented = true });

	/// <summary>
	/// Aggregate the given modules' per-module .classes.json files into one manifest.
	/// </summary>
	/// <remarks>
	/// A null path marks a module UnrealBuildTool knows has no reflected types, and is recorded
	/// as authoritative-empty. A file that is missing or will not parse leaves its module out
	/// entirely, so consumers see it as unknown rather than as empty; callers merging this result
	/// with a previous manifest must not reinstate such a module, or a stale list would be
	/// presented as authoritative.
	/// </remarks>
	public static NativeClassManifest Aggregate(string buildId, IReadOnlyDictionary<string, FileReference?> moduleToClassesJsonPath, ILogger logger)
	{
		NativeClassManifest result = new();
		result.BuildId = buildId;
		foreach ((string moduleName, FileReference? classesJsonPath) in moduleToClassesJsonPath)
		{
			if (classesJsonPath == null)
			{
				result.Modules[moduleName] = new UhtModuleClasses();
				continue;
			}
			if (!FileReference.Exists(classesJsonPath))
			{
				logger.LogWarning("Class manifest '{ClassesJsonPath}' for module {ModuleName} is missing; the module will be reported as unknown.", classesJsonPath, moduleName);
				continue;
			}
			try
			{
				using (FileStream stream = FileReference.Open(classesJsonPath, FileMode.Open, FileAccess.Read, FileShare.Read))
				{
					UhtModuleClasses? moduleClasses = JsonSerializer.Deserialize(stream, UhtJsonSerializerContext.Default.UhtModuleClasses);
					if (moduleClasses != null)
					{
						result.Modules[moduleName] = moduleClasses;
					}
				}
			}
			catch (Exception ex)
			{
				logger.LogWarning("Could not read class manifest '{ClassesJsonPath}' for module {ModuleName}: {Message}", classesJsonPath, moduleName, ex.Message);
			}
		}
		return result;
	}

	/// <summary>
	/// Read a manifest from disk, returning false on absence or malformation.
	/// </summary>
	/// <remarks>
	/// A file that exists but cannot be read is logged, because the caller cannot tell it apart
	/// from an absent one: both skip the merge that preserves other targets' modules, and the
	/// rewrite then drops those modules while keeping the same BuildId, which consumers still
	/// trust. Absence is the normal first-build case and stays quiet.
	/// </remarks>
	public static bool TryRead(FileReference fileName, [System.Diagnostics.CodeAnalysis.NotNullWhen(true)] out NativeClassManifest? manifest, ILogger logger)
	{
		manifest = null;
		if (!FileReference.Exists(fileName))
		{
			return false;
		}
		try
		{
			using (FileStream stream = FileReference.Open(fileName, FileMode.Open, FileAccess.Read, FileShare.Read))
			{
				manifest = JsonSerializer.Deserialize(stream, UnrealBuildToolJsonSerializerContext.Default.NativeClassManifest);
			}
		}
		catch (Exception ex)
		{
			manifest = null;
			logger.LogWarning("Could not read the existing class manifest '{File}': {Message}. Modules recorded in it by other targets will be dropped from the rewrite.", fileName, ex.Message);
		}
		return manifest != null;
	}

	/// <summary>
	/// Serialize the manifest to its on-disk text form. The write path compares this against the
	/// existing file's text, so every write must go through this one serialization.
	/// </summary>
	/// <remarks>
	/// Modules are ordered here rather than relied on to arrive ordered, so the same set of
	/// modules always produces the same bytes. A caller that merges a previous manifest into a
	/// fresh one would otherwise emit the merged-in entries last, and two targets sharing a
	/// directory would rewrite the file back and forth with identical content.
	/// </remarks>
	public static string ToJsonString(NativeClassManifest manifest)
	{
		NativeClassManifest ordered = new() { BuildId = manifest.BuildId };
		foreach ((string moduleName, UhtModuleClasses moduleClasses) in manifest.Modules.OrderBy(x => x.Key, StringComparer.Ordinal))
		{
			ordered.Modules.Add(moduleName, moduleClasses);
		}
		return JsonSerializer.Serialize(ordered, s_indentedContext.NativeClassManifest);
	}
}
