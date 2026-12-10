// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Collections.Generic;
using System.Text.Json.Serialization;

namespace EpicGames.UHT.Serialization;

/// <summary>
/// The reflected type names UnrealHeaderTool recorded for one module.
/// </summary>
/// <remarks>
/// Written by the ClassManifest exporter as a module's .classes.json, and read back by
/// UnrealBuildTool when it aggregates a binaries directory's .uclasses manifest. Shared rather than
/// declared on both sides so the two cannot drift. The module's name is not a field: the per-module
/// file is named for it, and the aggregate is keyed by it.
///
/// An empty instance is meaningful - it asserts the module defines no reflected types, which is
/// distinct from a module absent from the aggregate, which is merely unknown.
/// </remarks>
[JsonObjectCreationHandling(JsonObjectCreationHandling.Populate)]
public sealed class UhtModuleClasses
{
	/// <summary>
	/// Extension of a module's per-module file, written by the ClassManifest exporter into the
	/// module's UHT intermediate directory and read back by UnrealBuildTool.
	/// </summary>
	public const string FileExtension = ".classes.json";

	/// <summary>
	/// Engine names of the module's UClasses.
	/// </summary>
	public List<string> Classes { get; } = [];

	/// <summary>
	/// Engine names of the module's UScriptStructs.
	/// </summary>
	public List<string> Structs { get; } = [];

	/// <summary>
	/// Engine names of the module's UEnums.
	/// </summary>
	public List<string> Enums { get; } = [];

	/// <summary>
	/// The module's dynamic delegate signatures, by their object path within the module's /Script package:
	/// the engine name (Foo__DelegateSignature for FFoo), prefixed with the owning class's engine name and a
	/// colon when declared inside a class (Actor:Foo__DelegateSignature).
	/// </summary>
	public List<string> Delegates { get; } = [];

	/// <summary>
	/// Script names the module's classes, structs and enums are exposed under when their ScriptName meta-data
	/// renames them, mapped to the type's engine name. Every entry of a semicolon-separated ScriptName is listed:
	/// the first is the current name and the rest are deprecated aliases. Types without ScriptName are exposed
	/// under their engine name and have no entry.
	/// </summary>
	public SortedDictionary<string, string> ScriptNames { get; } = new(System.StringComparer.Ordinal);
}
