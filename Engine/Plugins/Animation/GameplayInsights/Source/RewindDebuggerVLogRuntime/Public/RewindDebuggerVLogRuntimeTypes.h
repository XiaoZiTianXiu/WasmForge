// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Logging/LogVerbosity.h"
#include "Misc/Guid.h"
#include "VisualLogger/VisualLoggerCategoryFilter.h"
#include "RewindDebuggerVLogRuntimeTypes.generated.h"

namespace UE::RewindDebugger
{

/**
 * Specific value for category verbosity levels waiting for their status provided by the remote process
 * or for categories not found by the remote process (edge case for now, but will be useful when allowing users to type manually a category)
 */
constexpr ELogVerbosity::Type UnknownVerbosity = ELogVerbosity::NumVerbosity;

PRAGMA_DISABLE_DEPRECATION_WARNINGS
USTRUCT()
struct UE_DEPRECATED(5.9, "Use FVisualLoggerCategoryFilterPayload (wire) or the widget-internal FLogCategoryFilterRow (UI row state) instead.") FLogCategoryVerbosity
{
	GENERATED_BODY()

	UPROPERTY()
	FName CategoryName;

	UPROPERTY()
	uint8 Verbosity = 0;

	ELogVerbosity::Type GetVerbosity() const
	{
		return static_cast<ELogVerbosity::Type>(Verbosity);
	}
};

USTRUCT()
struct FVerbosityFilteringStateChangeCommandMessage
{
	GENERATED_BODY()

	UPROPERTY()
	bool bEnableFiltering = false;
};

USTRUCT()
struct FVerbosityFilteringStateChangeResponseMessage
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid InstanceID = FGuid();

	UPROPERTY()
	bool bFilteringEnabled = false;
};

USTRUCT()
struct UE_DEPRECATED(5.9, "This message type is no longer used and will be removed") FLogCategoryStateChangeCommandMessage
{
	GENERATED_BODY()

	UPROPERTY()
	FLogCategoryVerbosity NewState;
};

USTRUCT()
struct UE_DEPRECATED(5.9, "This message type is no longer used and will be removed") FLogCategoryStateChangeResponseMessage
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid InstanceID = FGuid();

	UPROPERTY()
	FLogCategoryVerbosity NewState;
};

USTRUCT()
struct UE_DEPRECATED(5.9, "This message type is no longer used and will be removed") FLogCategoryStatusQueryMessage
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FLogCategoryVerbosity> Categories;
};

USTRUCT()
struct UE_DEPRECATED(5.9, "This message type is no longer used and will be removed") FLogCategoryStatusQueryResponseMessage
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid InstanceID = FGuid();

	UPROPERTY()
	bool bUsingVerbosityFilterWhenRecording = false;

	UPROPERTY()
	TArray<FLogCategoryVerbosity> Categories;
};
PRAGMA_ENABLE_DEPRECATION_WARNINGS

/**
 * Payload for a single VLog category filter row, used by the dedicated filtering layer's per-category and snapshot messages.
 * Mirrors UE::VisualLogger::FCategoryFilter on the runtime side.
 */
USTRUCT()
struct FVisualLoggerCategoryFilterPayload
{
	GENERATED_BODY()

	UPROPERTY()
	FName CategoryName;

	/*
	 * Packed bits matching UE::VisualLogger::FCategoryFilterPackedState's bit layout
	 * (RecordingMaxVerbosity, RenderingMaxVerbosity, bShouldRecord, bShouldRender, bRecordLabel, bRenderLabel).
	 * @see VisualLoggerCategoryFilter.h for the layout.
	 */
	UPROPERTY()
	uint32 PackedState = 0;
};

/**
 * Apply a per-bit field mask to a single category's filter row.
 * FieldMask carries the UE::VisualLogger::EFilterField bits selecting which fields of Payload.PackedState are authoritative;
 * all other fields are preserved on the runtime side.
 */
USTRUCT()
struct FVisualLoggerPerCategoryFilterCommandMessage
{
	GENERATED_BODY()

	UPROPERTY()
	FVisualLoggerCategoryFilterPayload Payload;

	// Defaults to "all fields authoritative". EFilterField is defined unconditionally in VisualLoggerCategoryFilter.h so this expression
	// also compiles in shipping builds where UE_DEBUG_RECORDING_ENABLED and UE_DEBUG_RENDERING_ENABLED are both 0 and the rest of that header is preprocessed out.
	UPROPERTY()
	uint16 FieldMask = static_cast<uint16>(UE::VisualLogger::EFilterField::All);
};

USTRUCT()
struct FVisualLoggerPerCategoryFilterResponseMessage
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid InstanceID = FGuid();

	UPROPERTY()
	FVisualLoggerCategoryFilterPayload Payload;
};

/**
 * Operation enum for FVisualLoggerBulkFilterCommandMessage.
 * Stored as uint8 in the wire format for forward-compat: unknown values on the receiver decay to ApplyToAll.
 */
UENUM()
enum class EVisualLoggerBulkFilterOperation : uint8
{
	ApplyToAll = 0,
	ResetAll = 1,
};

/**
 * Apply a bulk operation to every registered category filter row.
 *   - ApplyToAll: writes the masked fields of PackedState onto every category.
 *   - ResetAll: ignores PackedState and FieldMask, restores defaults.
 */
USTRUCT()
struct FVisualLoggerBulkFilterCommandMessage
{
	GENERATED_BODY()

	UPROPERTY()
	uint32 PackedState = 0;

	// Defaults to "all fields authoritative". EFilterField is defined unconditionally in VisualLoggerCategoryFilter.h so this expression
	// also compiles in shipping builds where UE_DEBUG_RECORDING_ENABLED and UE_DEBUG_RENDERING_ENABLED are both 0 and the rest of that header is preprocessed out.
	UPROPERTY()
	uint16 FieldMask = static_cast<uint16>(UE::VisualLogger::EFilterField::All);

	UPROPERTY()
	uint8 Operation = static_cast<uint8>(EVisualLoggerBulkFilterOperation::ApplyToAll);
};

USTRUCT()
struct FVisualLoggerBulkFilterResponseMessage
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid InstanceID = FGuid();
};

/**
 * Request a full snapshot of every registered VLog category filter row.
 * Used when a controller first attaches to a session, to populate the editor-side UI.
 * Empty payload by design - the message type itself is the request (mirrors FStopRecordingCommandMessage in RemoteSessionsManager.h).
 */
USTRUCT()
struct FVisualLoggerFilterSnapshotMessage
{
	GENERATED_BODY()
};

USTRUCT()
struct FVisualLoggerFilterSnapshotResponseMessage
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid InstanceID = FGuid();

	UPROPERTY()
	TArray<FVisualLoggerCategoryFilterPayload> Categories;

	/**
	 * Mirrors FVisualLogger::bUseVerbosityFilterWhenRecording on the remote at the time of the snapshot.
	 * Surfaced here so the controller-side UI (SLogCategoryFilter) can hydrate its toggle checkbox in a
	 * single round-trip.
	 */
	UPROPERTY()
	bool bUseVerbosityFilterWhenRecording = false;

	/**
	 * Mirrors FVisualLogger::bUseVerbosityFilterWhenRendering on the remote at the time of the snapshot.
	 * Symmetric counterpart of bUseVerbosityFilterWhenRecording for the immediate-render path.
	 * False on remotes built with UE_DEBUG_RENDERING_ENABLED=0 (the atomic does not exist there).
	 */
	UPROPERTY()
	bool bUseVerbosityFilterWhenRendering = false;

	/**
	 * True if the remote was built with UE_DEBUG_RECORDING_ENABLED.
	 * When false, Categories may still be populated (the registry exists whenever either output is enabled) but recording-side
	 * mutations (FVerbosityFilteringStateChangeCommandMessage, the ShouldRecord/RecordLabel field masks) are no-ops on the remote.
	 * Controller-side UI uses this to hide the recording column entirely when the remote cannot act on it.
	 */
	UPROPERTY()
	bool bRecordingSupported = false;

	/**
	 * True if the remote was built with UE_DEBUG_RENDERING_ENABLED.
	 * Symmetric to bRecordingSupported for the immediate-render path. The remote immediate-render path is currently
	 * not driven from the controller (rendering filters are local-only), but the flag is reported so the UI
	 * can describe the remote build accurately.
	 */
	UPROPERTY()
	bool bRenderingSupported = false;
};

/**
 * Structure specific to RewindDebugger VLog extension to store the states of the log categories in the session info struct.
 * The struct is stored as a DebuggerSpecificSessionData inside UE::TraceBasedDebuggers::FSessionInfo
 * and get be retrieved using GetDebuggerData<UE::RewindDebugger::FVLogExtensionSessionData>().
 */
USTRUCT()
struct FVLogExtensionSessionData
{
	GENERATED_BODY()

	// Explicit defaulted special members declared inside PRAGMA_DISABLE_DEPRECATION_WARNINGS so the UHT-generated reflection Copy<>
	// (which calls operator= as part of UE_FOREACH_FAKE_VTABLE_FUNC) does not trip on the deprecated LogCategoriesStatesByName below.
	// The pragma at the member declaration alone is not sufficient because the implicit copy is generated at first-use, not at member declaration.
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FVLogExtensionSessionData() = default;
	FVLogExtensionSessionData(const FVLogExtensionSessionData&) = default;
	FVLogExtensionSessionData(FVLogExtensionSessionData&&) = default;
	FVLogExtensionSessionData& operator=(const FVLogExtensionSessionData&) = default;
	FVLogExtensionSessionData& operator=(FVLogExtensionSessionData&&) = default;
	~FVLogExtensionSessionData() = default;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

#if WITH_EDITORONLY_DATA
	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	UE_DEPRECATED(5.9, "Use VisualLoggerCategoryFiltersByName instead")
	TMap<FName, FLogCategoryVerbosity> LogCategoriesStatesByName;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
#endif // WITH_EDITORONLY_DATA

	/**
	 * Per-category VLog filter state mirrored from the runtime.
	 * Keyed by category name; PackedState values match UE::VisualLogger::FCategoryFilterPackedState's bit layout.
	 * Single source of truth for both display and recording-side state on the controller.
	 */
	TMap<FName, uint32> VisualLoggerCategoryFiltersByName;

	FSimpleDelegate OnDataUpdated;

	/**
	 * FPlatformTime::Seconds() snapshot taken at the moment SLogCategoryFilter publishes FVisualLoggerFilterSnapshotMessage.
	 * 0.0 means no request is in flight.
	 */
	double SnapshotRequestTimeSeconds = 0.0;

	bool bUsingVerbosityFilterWhenRecording = false;
	bool bPendingRefresh = false;

	/**
	 * Set true on the first FVisualLoggerFilterSnapshotResponseMessage we receive for this session.
	 * Used by the controller-side widget (SLogCategoryFilter) to keep the switcher in the Waiting state until at least one full snapshot has populated VisualLoggerCategoryFiltersByName
	 * - a state-change response that arrives before the snapshot would otherwise flip the switcher to Ready and reveal a list of rows that are still all UnknownVerbosity.
	 */
	bool bSnapshotReceived = false;

	/**
	 * Set true by the controller-side timeout ticker when SnapshotRequestTimeSeconds is older than the configured grace period and no response has landed.
	 * Causes SLogCategoryFilter to flip the switcher to the timeout slot rather than stay in Waiting indefinitely.
	 * Cleared on the next successful snapshot response so a delayed-but-not-lost answer rehydrates the widget.
	 */
	bool bSnapshotTimedOut = false;

	/**
	 * Mirrored from FVisualLoggerFilterSnapshotResponseMessage.bRecordingSupported / bRenderingSupported / bUseVerbosityFilterWhenRendering.
	 */
	bool bRemoteRecordingSupported = false;
	bool bRemoteRenderingSupported = false;
	bool bUsingVerbosityFilterWhenRendering = false;

	void NotifyDataUpdated()
	{
		bPendingRefresh = false;
		OnDataUpdated.ExecuteIfBound();
	}
};

} // namespace UE::RewindDebugger
