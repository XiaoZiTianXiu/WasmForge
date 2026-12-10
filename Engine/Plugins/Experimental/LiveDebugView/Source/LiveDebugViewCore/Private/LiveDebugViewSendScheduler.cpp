// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugViewSendScheduler.h"

#include "Misc/Crc.h"

namespace UE::LiveDebugView
{

namespace Private
{

TArray<uint8> ToUtf8(const TCHAR* Text)
{
	const FTCHARToUTF8 Utf8(Text);
	return TArray<uint8>(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
}

} // namespace Private

FSerializedPayload::FSerializedPayload(TArray<uint8>&& InBytes)
	: Bytes(MoveTemp(InBytes))
	, Crc(FCrc::MemCrc32(Bytes.GetData(), Bytes.Num()))
{
}

void FSendScheduler::SetPending(const FString& Id, FPayload Payload)
{
	PendingPayloads.Add(Id, MoveTemp(Payload));
}

void FSendScheduler::AddBudget(double BytesPerSecond, double DeltaSeconds)
{
	BudgetBytesPerSecond = BytesPerSecond;
	BudgetBytes = FMath::Min(BudgetBytes + BytesPerSecond * DeltaSeconds, BytesPerSecond);
}

void FSendScheduler::RemoveInactive(TFunctionRef<bool(const FString&)> IsActive)
{
	TSet<FString> Removed;
	for (const FString& Id : ClientIds)
	{
		if (!IsActive(Id))
		{
			Removed.Add(Id);
		}
	}
	for (const FString& Id : Removed)
	{
		ClientIds.Remove(Id);
		LastQueued.Remove(Id);
		PendingPayloads.Remove(Id);
		SentCrcs.Remove(Id);
		LastSentTimes.Remove(Id);
		InFlight.Remove(Id);
		TooLargeCrcs.Remove(Id);
		AckTimeouts.Remove(Id);
		Removals.PushLast({ EOutgoingKind::Removal, Id });
	}
	for (auto It = PendingPayloads.CreateIterator(); It; ++It)
	{
		if (!ClientIds.Contains(It->Key) && !IsActive(It->Key))
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = TooLargeCrcs.CreateIterator(); It; ++It)
	{
		if (!IsActive(It->Key))
		{
			It.RemoveCurrent();
		}
	}
	for (auto It = AckTimeouts.CreateIterator(); It; ++It)
	{
		if (!IsActive(It->Key))
		{
			It.RemoveCurrent();
		}
	}

	for (const FString& Id : Removed)
	{
		if (const TDeque<FOutgoingChunk>* Chunks = ViewChunks.Find(Id))
		{
			for (const FOutgoingChunk& Chunk : *Chunks)
			{
				PayloadBytesQueued -= Chunk.Data.Num();
			}
			ViewChunks.Remove(Id);
			ViewChunkOrder.Remove(Id);
		}
	}
}

void FSendScheduler::QueuePending(double Now, TArray<FString>* OutTooLarge)
{
	// Unacked payloads are resent even if unchanged or nothing newer was set.
	for (auto It = InFlight.CreateIterator(); It; ++It)
	{
		if (It->Value.bFullySent && Now - It->Value.SentTime >= AckTimeoutSeconds)
		{
			const FPayload* Last = LastQueued.Find(It->Key);
			TPair<uint32, int32>& Timeouts = AckTimeouts.FindOrAdd(It->Key, { 0, 0 });
			const uint32 LastCrc = Last != nullptr ? (*Last)->Crc : 0;
			Timeouts = Timeouts.Key == LastCrc ? TPair<uint32, int32>(LastCrc, Timeouts.Value + 1) : TPair<uint32, int32>(LastCrc, 1);
			if (Timeouts.Value < MaxAckTimeoutsPerPayload)
			{
				SentCrcs.Remove(It->Key);
				if (Last != nullptr && !PendingPayloads.Contains(It->Key))
				{
					PendingPayloads.Add(It->Key, *Last);
				}
			}
			It.RemoveCurrent();
		}
	}

	// Least recently sent first, so one large, fast-changing view can't starve the others.
	TArray<FString> PendingIds;
	PendingPayloads.GetKeys(PendingIds);
	PendingIds.Sort([this](const FString& Left, const FString& Right)
	{
		return LastSentTimes.FindRef(Left) < LastSentTimes.FindRef(Right);
	});

	for (const FString& Id : PendingIds)
	{
		const FPayload Payload = PendingPayloads.FindChecked(Id);
		const TArray<uint8>& Bytes = Payload->Bytes;
		const uint32* SentCrc = SentCrcs.Find(Id);
		const FPayload* Last = LastQueued.Find(Id);
		if (SentCrc != nullptr && *SentCrc == Payload->Crc && Last != nullptr && (*Last == Payload || (*Last)->Bytes == Bytes))
		{
			PendingPayloads.Remove(Id);
			continue;
		}

		// Keep the newest version pending until the client has the previous one.
		if (InFlight.Contains(Id))
		{
			continue;
		}

		// Chunks are charged as they go out; this only stops queuing more while the budget is spent or the backlog is long.
		if (BudgetBytes <= 0.0)
		{
			break;
		}
		const double MaxBacklogBytes = MaxQueuedPayloadSeconds * BudgetBytesPerSecond;
		if (PayloadBytesQueued >= MaxBacklogBytes && static_cast<double>(Bytes.Num()) * (ViewChunkOrder.Num() + 1) > MaxBacklogBytes)
		{
			continue;
		}

		PendingPayloads.Remove(Id);
		if (const uint32* TooLargeCrc = TooLargeCrcs.Find(Id); TooLargeCrc != nullptr && *TooLargeCrc == Payload->Crc)
		{
			continue;
		}
		const int32 ChunkCount = FMath::Max(1, FMath::DivideAndRoundUp(Bytes.Num(), ChunkSize));
		if (ChunkCount > MaxChunksPerPayload)
		{
			// Dropped, keeping the client on its last good result.
			TooLargeCrcs.Add(Id, Payload->Crc);
			if (OutTooLarge != nullptr)
			{
				OutTooLarge->Add(Id);
			}
			continue;
		}

		const uint32 Sequence = NextSequence++;
		TDeque<FOutgoingChunk>& Chunks = ViewChunks.FindOrAdd(Id);
		if (Chunks.IsEmpty())
		{
			ViewChunkOrder.Add(Id);
		}
		for (int32 ChunkIndex = 0; ChunkIndex < ChunkCount; ++ChunkIndex)
		{
			const int32 Offset = ChunkIndex * ChunkSize;
			const int32 Size = FMath::Min(ChunkSize, Bytes.Num() - Offset);
			Chunks.PushLast({ EOutgoingKind::Result, Id, Sequence, ChunkIndex, ChunkCount, TArray<uint8>(Bytes.GetData() + Offset, Size) });
		}
		PayloadBytesQueued += Bytes.Num();
		SentCrcs.Add(Id, Payload->Crc);
		LastQueued.Add(Id, Payload);
		ClientIds.Add(Id);
		TooLargeCrcs.Remove(Id);
		LastSentTimes.Add(Id, Now);
		InFlight.Add(Id, { Sequence, Now, false });
	}
}

bool FSendScheduler::CanAcceptRequest() const
{
	return ResponsesQueued < MaxResponsesInFlight && ResponseBytesQueued < MaxQueuedResponseBytes;
}

void FSendScheduler::QueueResponse(int32 RequestId, TConstArrayView<uint8> Utf8Json)
{
	if (FMath::DivideAndRoundUp(Utf8Json.Num(), ChunkSize) > MaxChunksPerPayload)
	{
		QueueResponseChunks(RequestId, Private::ToUtf8(TEXT("{\"ok\":false,\"errors\":[\"The response was too large to send; narrow the request (e.g. a describe_actor filter)\"]}")));
		return;
	}
	if (ResponseBytesQueued + Utf8Json.Num() > MaxQueuedResponseBytes)
	{
		QueueResponseChunks(RequestId, Private::ToUtf8(TEXT("{\"ok\":false,\"errors\":[\"The request ran, but its reply was dropped because too many replies are waiting to go to this player; check its effect instead of repeating it\"]}")));
		return;
	}
	QueueResponseChunks(RequestId, Utf8Json);
}

bool FSendScheduler::QueueBusyResponse(int32 RequestId)
{
	if (ResponsesQueued >= MaxBusyResponsesQueued)
	{
		return false;
	}
	QueueResponseChunks(RequestId, Private::ToUtf8(TEXT("{\"ok\":false,\"busy\":true,\"errors\":[\"The server is still sending earlier replies to this player; wait for them (get_response) and try again\"]}")));
	return true;
}

void FSendScheduler::QueueResponseChunks(int32 RequestId, TConstArrayView<uint8> Utf8Json)
{
	const int32 ChunkCount = FMath::Max(1, FMath::DivideAndRoundUp(Utf8Json.Num(), ChunkSize));
	for (int32 ChunkIndex = 0; ChunkIndex < ChunkCount; ++ChunkIndex)
	{
		const int32 Offset = ChunkIndex * ChunkSize;
		const int32 Size = FMath::Min(ChunkSize, Utf8Json.Num() - Offset);
		ResponseChunks.PushLast({ EOutgoingKind::Response, FString(), static_cast<uint32>(RequestId), ChunkIndex, ChunkCount, TArray<uint8>(Utf8Json.GetData() + Offset, Size) });
	}
	ResponseBytesQueued += Utf8Json.Num();
	++ResponsesQueued;
}

bool FSendScheduler::PopChunk(double Now, FOutgoingChunk& OutChunk)
{
	// Ids go out with every removal and result chunk, so they're charged too.
	if (ResponseChunks.IsEmpty() && Removals.TryPopFirst(OutChunk))
	{
		BudgetBytes -= OutChunk.Id.Len();
		return true;
	}

	const bool bResponse = !ResponseChunks.IsEmpty();
	if (!bResponse && ViewChunkOrder.IsEmpty())
	{
		return false;
	}
	TDeque<FOutgoingChunk>& Queue = bResponse ? ResponseChunks : ViewChunks.FindChecked(ViewChunkOrder[0]);

	// Budget may go negative so a payload bigger than one second's budget still gets through, just less often.
	const double BorrowLimit = bResponse ? -FMath::Max(BudgetBytesPerSecond, static_cast<double>(ChunkSize)) : 0.0;
	if (BudgetBytes <= BorrowLimit)
	{
		return false;
	}

	verify(Queue.TryPopFirst(OutChunk));
	BudgetBytes -= OutChunk.Data.Num() + OutChunk.Id.Len();
	const bool bLastChunk = OutChunk.Index == OutChunk.Count - 1;
	if (bResponse)
	{
		ResponseBytesQueued -= OutChunk.Data.Num();
		if (bLastChunk)
		{
			--ResponsesQueued;
		}
	}
	else
	{
		PayloadBytesQueued -= OutChunk.Data.Num();
		const FString TurnId = ViewChunkOrder[0];
		ViewChunkOrder.RemoveAt(0);
		if (Queue.IsEmpty())
		{
			ViewChunks.Remove(TurnId);
		}
		else
		{
			ViewChunkOrder.Add(TurnId);
		}
		// The ack timeout runs from when the whole payload has gone out, not from when it was queued.
		FInFlight* Pending = InFlight.Find(OutChunk.Id);
		if (Pending != nullptr && Pending->Sequence == OutChunk.Number && bLastChunk)
		{
			Pending->bFullySent = true;
			Pending->SentTime = Now;
		}
	}
	return true;
}

void FSendScheduler::Acknowledge(const FString& Id, uint32 Sequence)
{
	if (const FInFlight* Sent = InFlight.Find(Id); Sent != nullptr && Sent->Sequence == Sequence && Sent->bFullySent)
	{
		InFlight.Remove(Id);
		AckTimeouts.Remove(Id);
	}
}

} // namespace UE::LiveDebugView
