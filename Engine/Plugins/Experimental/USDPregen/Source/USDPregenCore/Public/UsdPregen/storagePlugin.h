// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if USE_USD_SDK

#include "UsdPregen/pregen.h"

#include "UsdPregen/storageOptions.h"

#include "USDIncludesStart.h"
#include "pxr/pxr.h"
#include "USDIncludesEnd.h"

#include <string>
#include <memory>
#include <unordered_map>
#include <vector>

#define PREGEN_API USDPREGENCORE_API

PREGEN_NAMESPACE_OPEN_SCOPE

class ExtAssetDefinition;
class Manifest;
class TargetUid;

struct ManifestPayload;
struct ManifestLoadResult;
struct ManifestSaveResult;

using StoragePluginRefPtr = std::shared_ptr<class StoragePlugin>;

/// \class StoragePlugin
///
/// Abstract interface used to persist manifest data generated during
/// asset discovery and target generation.
///
/// Implementations define how serialized manifest payloads are stored
/// and retrieved for a given `TargetUid`. Storage backends may use the
/// filesystem, databases, remote services, or any other persistence
/// mechanism.
///
/// In addition to manifest persistence, this interface also controls how
/// generated Unreal assets are placed within the Unreal Engine Content
/// Browser (virtual filesystem). Implementations therefore define both:
///
///	  • the storage format and persistence strategy for manifest payloads
///	  • the naming and package layout for generated UAssets
///
/// StoragePlugin is intentionally stateless with respect to traversal.
/// Each request operates independently based solely on the supplied target
/// identifier.
class StoragePlugin
{
public:

	PREGEN_API StoragePlugin(const StorageOptions& options = {});

	PREGEN_API virtual ~StoragePlugin();

	/// Performs any one-time setup required to get the plugin into an
	/// operational state.
	///
	/// The base implementation performs no work and returns true.
	///
	/// \return Returns true on success, or false if initialization failed.
	PREGEN_API virtual bool Initialize();

	/// Performs cleanup prior to shutting down the plugin.
	///
	/// Plugins may override this method to release resources acquired during
	/// Initialize()
	///
	/// Shutdown() is intended to be paired with Initialize() as part of the
	/// plugin lifecycle and should typically be called explicitly by the
	/// owning system before destroying the plugin instance.
	///
	/// The base implementation performs no work and returns true.
	///
	/// \return Returns true on success, or false if clean shutdown failed.
	PREGEN_API virtual bool Shutdown();

	/// Load the serialized manifest payload associated with a target.
	///
	/// Returns:
	///		Loaded	     - manifest payload was successfully loaded
	///		DoesNotExist - a manifest does not exist for the target
	///		Error	     - an IO or validation failure occurred
	///
	/// When the status is `Loaded`, the returned result will contain the
	/// serialized payload.
	[[nodiscard]]
	PREGEN_API virtual ManifestLoadResult
	LoadManifestPayload(const TargetUid& targetUid) = 0;

	/// Store the serialized manifest payload for a target.
	///
	/// Implementations decide what "store" means: filesystem-backed plugins
	/// typically write the payload synchronously to disk, while UObject-based
	/// plugins may instead create an in-memory UAsset to be saved later.
	///
	/// Returns:
	///		Saved	 - manifest payload was successfully stored
	///		NotSaved - storage was intentionally skipped
	///		Error    - an IO or validation failure occurred
	[[nodiscard]]
	PREGEN_API virtual ManifestSaveResult
	StoreManifestPayload(const TargetUid& targetUid,
						 const ManifestPayload& payload) = 0;

	/// Make a previously-stored manifest durable (write it to its final
	/// destination) for implementations where there's a distinction between
	/// that and just "storing" the manifest.
	///
	/// Returns:
	///		Saved	 - manifest was made durable
	///		NotSaved - nothing to persist (already durable, or never stored)
	///		Error    - an IO or validation failure occurred
	[[nodiscard]]
	PREGEN_API virtual ManifestSaveResult
	PersistManifestPayload(const TargetUid& targetUid);

	/// Serialize an in-memory Manifest into a payload suitable for storage.
	///
	[[nodiscard]]
	PREGEN_API virtual ManifestPayload
	SerializeManifest(const Manifest& manifest) = 0;

	/// Deserialize a payload into an in-memory Manifest instance.
	///
	[[nodiscard]]
	PREGEN_API virtual Manifest
	DeserializeManifestPayload(const ManifestPayload& payload) = 0;

	/// Generate the name for a UAsset created from a discovered asset.
	///
	/// Implementations may derive names from the asset definition hierarchy,
	/// the asset identifier, and the requested Unreal asset type.
	PREGEN_API virtual std::string
	GetNameForUAsset(const TargetUid& targetUid,
					 const std::vector<const ExtAssetDefinition*>& definitions,
		             const std::string& assetType) = 0;

	/// Generate the package sub-path used when creating a UAsset.
	///
	/// The returned path is typically relative to a project content root
	/// and determines where the asset will appear within the Unreal Engine
	/// Content Browser.
	PREGEN_API virtual std::string
	GetPackageSubPathForUAsset(const TargetUid& targetUid,
		                       const std::vector<const ExtAssetDefinition*>& definitions,
							   const std::string& assetType) = 0;

	/// Determine the storage path for the manifest of `targetUid`.
	///
	/// The format of the returned path is plugin-specific (filesystem path,
	/// Unreal Engine package name, etc.) and is opaque to the framework.
	/// This method is the seam plugins override to control where manifests
	/// are stored.
	PREGEN_API virtual std::string
	GetPathForManifest(const TargetUid& targetUid) = 0;

	/// Default template used by ResolvePackageSubPathTemplate when no
	/// explicit template is provided. Equivalent to
	/// "assets/${$DEFINITION_NAME}/${versions/$DEFINITION_VERSION}/${permutations/id_$PERMUTATION_ID}",
	/// which produces e.g. "assets/tree_02/versions/v01/permutations/id_85e22dfb35c5"
	/// when all three placeholders have values, and collapses to just
	/// "assets/tree_02" when version and permutation are both empty.
	/// The "id_" prefix on the permutation segment keeps the leaf folder
	/// name from starting with a digit (the permutation uid is a hex hash)
	PREGEN_API static const std::string& DefaultPackageSubPathTemplate();

	/// Resolve placeholders in `templateStr` and return the
	/// final package sub-path. Designed to be reused by all storage
	/// plugin implementations so the substitution semantics stay
	/// consistent.
	///
	/// Each placeholder is meant to take the form of a `${...}` block,
	/// with one or more $PLACEHOLDERs inside of it. When the $PLACEHOLDER
	/// has value, the whole contents of the block are used, but when it
	/// does not the entire block is skipped.
	///
	/// For example, if we have
	/// 	- DEFINITION_NAME = "Ball"
	/// 	- DEFINITION_VERSION = "" (or no value)
	///		- PERMUTATION_ID = "my_perm"
	/// 	- templateStr = "assets/${$DEFINITION_NAME}/${versions/$DEFINITION_VERSION}/${permutations/$PERMUTATION_ID}"
	///
	/// Then this function will return "assets/Ball/permutations/my_perm"
	///
	/// Recognized $PLACEHOLDERS:
	///   DEFINITION_NAME    - definitions.back().GetName()
	///   DEFINITION_VERSION - definitions.back().GetVersion()
	///   DEFINITION_UID     - definitions.back().GetUniqueId()
	///   PERMUTATION_ID     - targetUid.GetPermutationUid()
	///   ASSET_TYPE         - the assetType parameter
	///   METADATA:KEY       - looks up KEY in the leaf definition's
	///                        metadata VtDictionary (populated from USD
	///                        assetInfo, less the built-in keys). Nested
	///                        dicts are descended via colon-separated
	///                        paths, e.g. METADATA:nested:subcategory.
	///                        Non-scalar leaf values (dicts/arrays) and
	///                        missing keys both resolve to empty.
	///
	/// `extraSubstitutions` is consulted first and overrides the built-in
	/// placeholders
	PREGEN_API static std::string
	ResolvePackageSubPathTemplate(
		const std::string& templateStr,
		const TargetUid& targetUid,
		const std::vector<const ExtAssetDefinition*>& definitions,
		const std::string& assetType,
		const std::unordered_map<std::string, std::string>& extraSubstitutions = {}
	);

	PREGEN_API const StorageOptions& GetOptions() const;

private:

	StorageOptions _options;
};

PREGEN_NAMESPACE_CLOSE_SCOPE

#undef PREGEN_API

#endif // USE_USD_SDK
