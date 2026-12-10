// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "IO/IoChunkId.h"

// This header is engine-internal. Backends that want to honor a prioritizer
// (today: the on-demand HTTP backend) accept an instance via their own setter
// — e.g. UE::FHttpIoDispatcher::SetPrioritizer(IIoDispatcherPrioritizer*).
// External consumers that simply want to feed metadata into the prioritizer
// should use the public free functions in Core/Public/IO/IoStoreChunkMetadata.h.

/**
 * Engine-internal interface for computing priorities for in-flight IoStore requests.
 *
 * Implementations are owned by whichever module produces priority decisions
 * (today the IoStorePrioritization plugin) and registered with whichever backend
 * consumes them (today the HTTP backend, via FHttpIoDispatcher::SetPrioritizer).
 * The interface is intentionally minimal so other backends can adopt the same
 * pattern by adding their own setter.
 *
 * GetPriority should be a pure function of (ChunkId, CurrentPriority, currently-
 * cached metadata) — fast enough to be called for every in-flight request on
 * each prioritization pass. Side effects belong elsewhere.
 */
class IIoDispatcherPrioritizer
{
public:
	virtual ~IIoDispatcherPrioritizer() = default;

	/**
	 * Return the priority this request should currently have.
	 * Called by whichever backend has been given an instance via its setter
	 * (today the HTTP backend, from inside its request-queue mutex). Must be
	 * thread-safe with respect to whatever metadata backing store the
	 * implementation reads from (typically the registered IIoChunkMetadataSink).
	 *
	 * Implementations must not acquire any IO-backend lock from inside
	 * GetPriority — the caller may hold backend locks. Rule evaluation should
	 * read from in-memory metadata caches only.
	 *
	 * @param ChunkId          The chunk being read.
	 * @param CurrentPriority  The request's current priority — exposed to rules
	 *                         as `Request.Priority` and used as the fallback
	 *                         when no rule matches.
	 */
	virtual int32 GetPriority(const FIoChunkId& ChunkId, int32 CurrentPriority) = 0;

	/**
	 * Signal that priorities should be re-evaluated soon. Any backend honoring
	 * a prioritizer drains this flag on its next tick and calls GetPriority for
	 * each eligible in-flight request. Call from the prioritizer's own tick or
	 * from game code after metadata changes. Thread-safe.
	 *
	 * The signal is intentionally instance-agnostic — multiple backends with
	 * different prioritizers all observe the same flag. This is the point of
	 * coupling between rule changes and re-evaluation passes; what gets
	 * re-evaluated is decided per-backend by which prioritizer its setter holds.
	 */
	static CORE_API void RequestPriorityUpdate();

	/**
	 * Drain the update flag set by RequestPriorityUpdate(). Returns true if
	 * an update was requested since the last call. Engine-internal: called by
	 * the backend that owns the prioritizable request queue.
	 * Thread-safe.
	 */
	static CORE_API bool ConsumePriorityUpdateRequest();
};
