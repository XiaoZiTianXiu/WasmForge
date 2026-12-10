// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if USE_USD_SDK

#include "UsdPregen/pregen.h"

#include "USDIncludesStart.h"
#include "USDIncludesEnd.h"

#include <string>

#define PREGEN_API USDPREGENCORE_API

PREGEN_NAMESPACE_OPEN_SCOPE

/// \struct StorageOptions
///
/// Options forwarded to a storage plugin at construction time, via
/// StoragePluginRegistry::Create. Each plugin interprets fields it
/// understands and ignores the rest. Empty fields mean "use the
/// plugin's own default".
///
/// Example:
///     StorageOptions options;
///     options.storagePluginName = "json_storage";
///     options.manifestDir = "/tmp/manifests";
///     options.packageSubPathTemplate
///         = "assets/${$DEFINITION_NAME}/${permutations/id_$PERMUTATION_ID}";
///     auto storage = StoragePluginRegistry::GetInstance().Create(options);
struct StorageOptions
{
	/// Name of the storage plugin to use. An empty string will use the
	/// built-in JSON plugin ("json_storage"). The registry looks the
	/// name up in its factory map to construct the right plugin
	/// implementation.
	std::string storagePluginName;

	/// Directory where manifest files should be written.
	///
	/// Used by JsonStoragePlugin (filesystem-backed JSON storage).
	/// UObject-backed plugins ignore this since their manifests are
	/// UAssets, not files on disk.
	///
	/// Empty => plugin default (JsonStoragePlugin falls back to the
	/// USDPREGEN_DEFAULT_STORAGE_DIR environment variable, and then to
	/// "<HOME>/UE_UsdPregen_Manifests").
	std::string manifestDir;

	/// Template used by GetPackageSubPathForUAsset to build the
	/// content-browser sub-path for generated UAssets.
	///
	/// Syntax and recognized placeholders are documented on
	/// StoragePlugin::ResolvePackageSubPathTemplate.
	///
	/// Example: "assets/${$DEFINITION_NAME}/${permutations/id_$PERMUTATION_ID}"
	/// with name "tree_02" and permutation "85e22dfb35c5" produces
	/// "assets/tree_02/permutations/id_85e22dfb35c5"
	///
	/// Empty => plugin default
	/// (StoragePlugin::DefaultPackageSubPathTemplate).
	std::string packageSubPathTemplate;

	PREGEN_API bool operator==(const StorageOptions& rhs) const;

	PREGEN_API bool operator!=(const StorageOptions& rhs) const;

	PREGEN_API std::string DumpToString() const;
};

PREGEN_NAMESPACE_CLOSE_SCOPE

#undef PREGEN_API

#endif // USE_USD_SDK
