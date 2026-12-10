// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;
using System.Text.Json;
using System.Threading.Tasks;
using EpicGames.UHT.Serialization;
using EpicGames.UHT.Tables;
using EpicGames.UHT.Types;
using EpicGames.UHT.Utils;

namespace EpicGames.UHT.Exporters.ClassManifest;

/// <summary>
/// Writes each module's reflected type names to its .classes.json file.
/// </summary>
/// <remarks>
/// UnrealBuildTool aggregates these per binaries directory into a BuildId-stamped .uclasses
/// manifest, a sibling of the .modules manifest, so runtime demand-load tooling can answer "which
/// unloaded module defines this class?" without loading modules or parsing binaries. A monolithic
/// target that opts in gets one manifest beside its executable instead, with an empty BuildId.
///
/// Emission is a pure projection of what the headers already declare: no policy, no timestamps,
/// deterministic bytes. Targets that share a module's intermediate directory therefore produce
/// identical files, by the same argument that lets them share generated code.
/// </remarks>
[UnrealHeaderTool]
internal sealed class UhtClassManifestExporter
{
	[UhtExporter(Name = "ClassManifest", Description = "Per-module manifest of reflected type names for demand-load tooling", Options = UhtExporterOptions.Default)]
	public static void ClassManifestExporter(IUhtExportFactory factory)
	{
		List<Task?> moduleTasks = new(factory.Session.Modules.Count);
		foreach (UhtModule module in factory.Session.Modules)
		{
			// A precompiled module's output directory belongs to the installed build, not to this
			// one, and nothing may be written there. Leaving the module out records it as unknown:
			// UHT parses its headers to resolve types, but this build does not own its type list.
			if (!module.Module.SaveExportedHeaders)
			{
				continue;
			}
			moduleTasks.Add(factory.CreateTask(
				taskFactory =>
				{
					UhtModuleClasses manifest = new();
					foreach (UhtPackage package in module.Packages)
					{
						Collect(manifest, package);
					}
					// Deterministic output: type discovery order follows header processing order,
					// which is not contractual.
					manifest.Classes.Sort(System.StringComparer.Ordinal);
					manifest.Structs.Sort(System.StringComparer.Ordinal);
					manifest.Enums.Sort(System.StringComparer.Ordinal);
					manifest.Delegates.Sort(System.StringComparer.Ordinal);
					// Always written, even when empty: an EMPTY entry is authoritative ("this
					// module defines no reflected types"), and skipping the write would leave a
					// stale file from an earlier header set for the aggregation to trust.
					string manifestPath = taskFactory.MakePath(module, UhtModuleClasses.FileExtension);
					taskFactory.CommitOutput(manifestPath, JsonSerializer.Serialize(manifest, UhtJsonSerializerContext.Default.UhtModuleClasses));
				}));
		}

		List<Task> pendingTasks = new(moduleTasks.Count);
		foreach (Task? moduleTask in moduleTasks)
		{
			if (moduleTask != null)
			{
				pendingTasks.Add(moduleTask);
			}
		}
		Task.WaitAll([.. pendingTasks]);
	}

	private static void Collect(UhtModuleClasses manifest, UhtType type)
	{
		switch (type)
		{
			// The C++ IFoo half of a UINTERFACE shares the UFoo interface's engine name, so
			// recording both would list every interface twice.
			case UhtClass { ClassType: UhtClassType.NativeInterface }:
				break;
			case UhtClass classType:
				manifest.Classes.Add(classType.EngineName);
				CollectScriptNames(manifest, classType);
				break;
			case UhtScriptStruct structType:
				manifest.Structs.Add(structType.EngineName);
				CollectScriptNames(manifest, structType);
				break;
			case UhtEnum enumType:
				manifest.Enums.Add(enumType.EngineName);
				CollectScriptNames(manifest, enumType);
				break;
			case UhtFunction functionType when functionType.FunctionType.IsDelegate():
				manifest.Delegates.Add(functionType.Outer is UhtClass owner
					? $"{owner.EngineName}:{functionType.EngineName}"
					: functionType.EngineName);
				break;
			default:
				break;
		}

		foreach (UhtType child in type.Children)
		{
			Collect(manifest, child);
		}
	}

	private static void CollectScriptNames(UhtModuleClasses manifest, UhtType type)
	{
		if (!type.MetaData.TryGetValue(UhtNames.ScriptName, out string? scriptNames))
		{
			return;
		}
		foreach (string scriptName in scriptNames.Split(';', System.StringSplitOptions.TrimEntries | System.StringSplitOptions.RemoveEmptyEntries))
		{
			// Two types claiming one name is a conflict for the script layer too; keeping the ordinal-first
			// engine name keeps the output deterministic
			if (!manifest.ScriptNames.TryGetValue(scriptName, out string? existing) || System.StringComparer.Ordinal.Compare(type.EngineName, existing) < 0)
			{
				manifest.ScriptNames[scriptName] = type.EngineName;
			}
		}
	}
}
