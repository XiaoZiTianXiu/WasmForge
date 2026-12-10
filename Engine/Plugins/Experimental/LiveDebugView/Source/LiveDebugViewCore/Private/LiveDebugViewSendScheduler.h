// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Deque.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

namespace UE::LiveDebugView
{

/** A serialized result and its CRC, computed once and shared by every replicator it goes to. */
struct FSerializedPayload
{
	explicit FSerializedPayload(TArray<uint8>&& InBytes);

	TArray<uint8> Bytes;
	uint32 Crc = 0;
};

using FPayload = TSharedRef<const FSerializedPayload>;

[[nodiscard]] inline FPayload MakeSerializedPayload(TArray<uint8>&& Bytes)
{
	return MakeShared<const FSerializedPayload>(MoveTemp(Bytes));
}

enum class EOutgoingKind : uint8
{
	/** A chunk of a view or tracker result. */
	Result,
	/** Tells the client to drop the result Id. Carries no data. */
	Removal,
	/** A chunk of a forwarded request's response. */
	Response
};

/** One reliable RPC waiting to go out: a chunk of a view result or of a forwarded request's response, or a removal. */
struct FOutgoingChunk
{
	EOutgoingKind Kind = EOutgoingKind::Result;
	FString Id;
	/** Payload sequence for results, request id for responses. */
	uint32 Number = 0;
	int32 Index = 0;
	int32 Count = 0;
	TArray<uint8> Data;
};

/**
 * Decides what one ALiveDebugViewReplicator sends and when, with no engine state. Changed results only, one payload in
 * flight per id; send order is responses (may overdraw the byte budget by a second), removals, then result chunks, ids
 * taking turns chunk by chunk.
 */
class FSendScheduler
{
public:
	static constexpr int32 ChunkSize = 4096;
	static constexpr int32 MaxChunksPerPayload = 1024;
	static constexpr double AckTimeoutSeconds = 5.0;
	/** Ack timeouts in a row on one payload before it stops being resent; a client that can't read it never acks. */
	static constexpr int32 MaxAckTimeoutsPerPayload = 3;
	static constexpr int32 MaxResponsesInFlight = 4;
	static constexpr int32 MaxBusyResponsesQueued = 2 * MaxResponsesInFlight;
	static constexpr int64 MaxQueuedResponseBytes = 8 * 1024 * 1024;
	/**
	 * New payloads wait while the result chunks already queued would take this long to send at the current budget, unless
	 * the payload's turns alongside the ids already queued would send it within that time anyway.
	 */
	static constexpr double MaxQueuedPayloadSeconds = 2.0;

	/** The latest serialized result for Id, replacing any version not yet queued. */
	void SetPending(const FString& Id, FPayload Payload);

	/** Adds DeltaSeconds of budget at BytesPerSecond, banking at most one second's worth. */
	void AddBudget(double BytesPerSecond, double DeltaSeconds);

	/** Forgets ids IsActive rejects, queuing a removal for each one the client may have. */
	void RemoveInactive(TFunctionRef<bool(const FString&)> IsActive);

	/**
	 * Queues changed pending payloads as chunks, least recently sent first, while the budget lasts and the backlog is short.
	 * Oversized ones go to OutTooLarge and are remembered, so HasResult stays true for them until a payload that fits is queued.
	 */
	void QueuePending(double Now, TArray<FString>* OutTooLarge = nullptr);

	/** False when a forwarded request should be answered with a busy error instead of being run. */
	bool CanAcceptRequest() const;

	/** Queues an executed request's UTF-8 JSON response, replacing it with a short error when it's too large or too much is queued. */
	void QueueResponse(int32 RequestId, TConstArrayView<uint8> Utf8Json);

	/** Queues the busy error for a request that wasn't run. False, queuing nothing, once MaxBusyResponsesQueued are waiting. */
	bool QueueBusyResponse(int32 RequestId);

	/** The next chunk allowed out now, charging the budget; false when nothing may go yet. */
	bool PopChunk(double Now, FOutgoingChunk& OutChunk);

	/** The client has the whole payload Sequence for Id. Ignored until every chunk of it has gone out. */
	void Acknowledge(const FString& Id, uint32 Sequence);

	/** Id has a payload waiting, the client may have one, or its latest was too large to send; and it hasn't been removed since. */
	bool HasResult(const FString& Id) const
	{
		return ClientIds.Contains(Id) || PendingPayloads.Contains(Id) || TooLargeCrcs.Contains(Id);
	}

	int64 GetPayloadBytesQueued() const
	{
		return PayloadBytesQueued;
	}

	int32 GetResponsesQueued() const
	{
		return ResponsesQueued;
	}

	double GetBudgetBytes() const
	{
		return BudgetBytes;
	}

	bool HasQueuedChunks() const
	{
		return !ResponseChunks.IsEmpty() || !Removals.IsEmpty() || !ViewChunks.IsEmpty();
	}

private:
	struct FInFlight
	{
		uint32 Sequence = 0;
		double SentTime = 0.0;
		/** Every chunk has gone out; the ack timeout only runs from then. */
		bool bFullySent = false;
	};

	void QueueResponseChunks(int32 RequestId, TConstArrayView<uint8> Utf8Json);

	TMap<FString, FPayload> PendingPayloads;
	/** CRC of the last payload queued per id; cleared on ack timeout to force a resend. */
	TMap<FString, uint32> SentCrcs;
	/** Ids the client may hold a result for: queued at least once and not removed since. */
	TSet<FString> ClientIds;
	/** The last payload queued per id, sent again when its ack times out. */
	TMap<FString, FPayload> LastQueued;
	/** CRC of the latest oversized payload per id, dropped instead of queued. */
	TMap<FString, uint32> TooLargeCrcs;
	/** CRC of the payload whose ack last timed out per id, and how many times in a row. */
	TMap<FString, TPair<uint32, int32>> AckTimeouts;
	TMap<FString, double> LastSentTimes;
	TMap<FString, FInFlight> InFlight;
	TDeque<FOutgoingChunk> ResponseChunks;
	TDeque<FOutgoingChunk> Removals;
	/** Result chunks per id, in order; ids take turns so one large payload can't hold up the others. */
	TMap<FString, TDeque<FOutgoingChunk>> ViewChunks;
	/** Ids with chunks in ViewChunks, whose turn is next first. */
	TArray<FString> ViewChunkOrder;
	/** Wraps; sequences are only compared for equality. */
	uint32 NextSequence = 0;
	double BudgetBytes = 0.0;
	double BudgetBytesPerSecond = 0.0;
	int32 ResponsesQueued = 0;
	int64 ResponseBytesQueued = 0;
	int64 PayloadBytesQueued = 0;
};

} // namespace UE::LiveDebugView
