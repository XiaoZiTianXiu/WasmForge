// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Commandlets/Commandlet.h"
#include "Containers/Set.h"
#include "Containers/SortedMap.h"
#include "Containers/UnrealString.h"

#include "ModelContextProtocolToolHashMappingCommandlet.generated.h"

/**
 * Writes a JSON mapping of blake3 tool and toolset identifier hashes (as emitted by UE::ModelContextProtocol::Analytics::HashToolIdentifier) to their human-readable names. The mapping lets downstream consumers decode ToolNameHash / ToolsetNameHash fields in analytics events.
 *
 * Usage:
 *   UnrealEditor-Cmd.exe <uproject> <TargetName> -run=ModelContextProtocolToolHashMapping [-Output=<path>] [-AutoCheckOut -SCCProvider=<provider>] [-TickEngineSeconds=<float>] [-Print]
 *
 * Default output path is <ProjectDir>/Build/ModelContextProtocol/ToolHashMapping.json, the checked-in canonical location. Local runs read and merge into the same file so they participate in the append-only history; pass -Output= to redirect elsewhere.
 *
 * Pass -AutoCheckOut together with -SCCProvider=<provider> to have the commandlet open the existing mapping for edit before writing. Without these the read-only attribute on a freshly synced workspace will fail the write step; in that case run `p4 edit` (or your provider's equivalent) manually.
 *
 * Only tools registered with IModelContextProtocolModule at enumeration time are captured.
 *
 * Toolsets packaged as explicitly-loaded Game Feature Plugins are not active by default and must be activated before enumeration via -ExecCmds (use the `LoadGameFeaturePlugin` console command).
 *
 * Because commandlets do not run the normal editor tick loop, the commandlet manually drives engine frames for -TickEngineSeconds (default 30.0) so async GFP activations and their downstream toolset registrations can complete before the mapping is built. Pass -TickEngineSeconds=0 to skip the loop entirely. The default is sized for a typical GFP activation; bump it higher for larger aggregates or cold caches.
 *
 * The mapping file is append-only across runs: if the output path already holds a valid mapping, its entries are loaded first and the freshly enumerated tools are merged on top. This preserves hashes for tools that have since been renamed or removed, so historical analytics rows from older client builds remain decodable. Delete the file before running to force a fresh mapping; a malformed prior file is treated as an error rather than silently discarded.
 *
 * Example that activates a toolset aggregate GFP before enumerating:
 *   UnrealEditor-Cmd.exe <uproject> <EditorTarget> -run=ModelContextProtocolToolHashMapping -ExecCmds="LoadGameFeaturePlugin <YourToolsetsPluginName>"
 */
UCLASS()
class UModelContextProtocolToolHashMappingCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	//~ Begin UCommandlet Interface
	virtual int32 Main(const FString& Params) override;
	//~ End UCommandlet Interface

	/**
	 * Builds the hash -> name maps from a deduplicated set of tool names. Entries are added to the supplied maps; pre-populated entries are preserved so the same call can be used both to build a fresh mapping and to layer new tools onto a previously loaded one. Exposed as a static method so tests can exercise the split-at-last-dot, top-level-sentinel, and sorted-output behavior without driving a full commandlet run.
	 */
	static MODELCONTEXTPROTOCOLEDITOR_API void BuildHashMaps(const TSet<FString>& Names, TSortedMap<FString, FString>& OutTools, TSortedMap<FString, FString>& OutToolsets);

	/**
	 * Parses a hash-mapping JSON document produced by a previous commandlet run and merges its entries into the supplied maps. Returns false if the JSON is structurally invalid; partial parsing leaves whatever entries were successfully read in place. Exposed as a static method so tests can validate the parse path without touching the filesystem.
	 */
	static MODELCONTEXTPROTOCOLEDITOR_API bool ParseHashMapsFromJson(const FString& Json, TSortedMap<FString, FString>& OutTools, TSortedMap<FString, FString>& OutToolsets);
};
