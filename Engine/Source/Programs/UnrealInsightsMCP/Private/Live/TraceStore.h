// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"
#include "Misc/Guid.h"

#include <atomic>

/**
 * A minimal client of UnrealTraceServer's store (UE::Trace::FStoreClient), for trace_stop's auto_open of a trace sent to
 * a trace server. The store client's calls block on the network without a timeout, so LiveTrace.cpp runs these on a
 * thread of their own: the daemon's main thread serves every request.
 */
namespace UE::InsightsMCP::LiveTrace
{
	/**
	 * The port UnrealTraceServer's store answers clients on by default; traces go to its recorder port, 1981 by default. A
	 * server can be set to another store port (StorePort in its Settings.ini, or --port), which the target's endpoint does
	 * not tell: it names the recorder port only. trace_stop's store_port names it.
	 */
	inline constexpr uint16 TraceStorePort = 1989;

	/** A trace in a store, as the store reports it. */
	struct FStoreTrace
	{
		/** The store's IPv4 address, as the connection to it reached it (a.b.c.d); empty when unknown. */
		FString StoreAddress;

		/** The store's id for the trace. */
		uint32 TraceId = 0;

		/** The trace's file, as a path on the store's computer. */
		FString FilePath;

		/** Whether the store still receives the trace: it keeps a session for a trace until it has closed its file. */
		bool bReceiving = false;
	};

	/** What FindReceivingTrace found. */
	enum class EStoreLookup : uint8
	{
		Found,
		/** The store answered, and receives no trace with that guid: none, or not yet (it learns the guid once it has read the trace's metadata). */
		NotListed,
		/** The store could not be asked, or did not list the trace's file. */
		Failed,
	};

	/**
	 * Connects to the store on Host:Port and finds the trace it receives with TraceGuid, among its sessions: a store keeps
	 * a session only while it receives the trace, and the trace guid is in its session only, so this must run before the
	 * trace stops. Blocks; OutError says why when the trace is not found.
	 */
	[[nodiscard]] EStoreLookup FindReceivingTrace(const FString& Host, uint16 Port, const FGuid& TraceGuid, FStoreTrace& OutTrace, FString& OutError);

	/**
	 * Asks the store on Port about every 100 ms whether it still receives the trace, until it does not, WaitSeconds have
	 * passed or bAbandon is set; then, once the store has closed the trace's file, reads the file's path again. Connects to
	 * the address FindReceivingTrace reached (InOutTrace.StoreAddress), or to Host when that is unknown: a host name can
	 * resolve to another store the second time. Blocks; false with the reason when the store cannot be asked, or no longer
	 * lists the trace.
	 */
	[[nodiscard]] bool AwaitStoreTraceComplete(const FString& Host, uint16 Port, double WaitSeconds, const std::atomic<bool>& bAbandon, FStoreTrace& InOutTrace, FString& OutError);

} // namespace UE::InsightsMCP::LiveTrace
