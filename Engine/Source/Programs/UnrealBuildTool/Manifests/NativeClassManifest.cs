// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.Text.Json.Serialization;
using EpicGames.UHT.Serialization;

namespace UnrealBuildTool.Manifests;

/// <summary>
/// A binaries directory's aggregated native-class manifest: the reflected type names
/// UnrealHeaderTool recorded for each of the directory's modules.
/// </summary>
/// <remarks>
/// Written as a sibling of the .modules manifest with the .uclasses extension, stamped with the
/// same BuildId. Runtime demand-load tooling reads it to answer "which unloaded module defines
/// this class?" without loading modules or parsing binaries.
///
/// A monolithic target that opts in (TargetRules.bSupportDelayedCompiledInTypes) instead gets
/// one beside its executable, listing the modules linked into it except precompiled ones. That
/// one has no sibling .modules, an empty BuildId, and is never merged with a previous version.
///
/// A module listed here is authoritative even when its lists are empty; a module absent from
/// every manifest is unknown, which is the case for modules UnrealHeaderTool never ran over
/// locally. Consumers must keep the two apart: empty means "defines nothing", missing means
/// "no answer".
///
/// Kept out of the .modules manifest deliberately. That file is parsed on the hot boot path by
/// every modular process, and the class data would multiply its size by roughly 50x.
/// </remarks>
class NativeClassManifest
{
	/// <summary>
	/// Extension of the aggregated manifest. A directory's manifest is its .modules manifest file
	/// with this extension, so the two stay side by side under every decoration scheme and
	/// consumers can find one from the other.
	/// </summary>
	public const string FileExtension = ".uclasses";

	/// <summary>
	/// The build id, matching the .modules manifest written by the same WriteMetadata action.
	/// Consumers validate this against the sibling .modules BuildId and ignore the file on
	/// mismatch. Empty for the manifest beside a monolithic executable, which has no sibling.
	/// </summary>
	public string BuildId { get; set; } = String.Empty;

	/// <summary>
	/// Module name to that module's reflected type names.
	/// </summary>
	/// <remarks>
	/// Required when reading: a file without it would otherwise load as a valid manifest with no
	/// modules, and a merge would then drop every module another target recorded in it.
	/// </remarks>
	[JsonRequired]
	public Dictionary<string, UhtModuleClasses> Modules { get; set; } = [];
}
