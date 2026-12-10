// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Net/QueuedActorChannel.h"
#include "Net/Core/Trace/NetTrace.h"
#include "Net/DataChannel.h"
#include "Net/DataBunch.h"
#include "Net/OutBunchSplitter.h"
#include "Engine/NetConnection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(QueuedActorChannel)

static int32 GMaxQueuedActorChannelBunches = 8192;
static FAutoConsoleVariableRef CVarMaxQueuedActorChannelBunches(
	TEXT("net.MaxQueuedActorChannelBunches"),
	GMaxQueuedActorChannelBunches,
	TEXT("Maximum number of bunches that can be queued on a UQueuedActorChannel before the connection is closed with RPCReliableBufferOverflow.")
);

// ----------------------------------------------------------------------------

UQueuedActorChannel::UQueuedActorChannel(const FObjectInitializer& ObjectInitializer)
: UActorChannel(ObjectInitializer)
{
	ChName = FName("QueuedActor");
}

void UQueuedActorChannel::Init(UNetConnection* InConnection, int32 InChIndex, EChannelCreateFlags CreateFlags)
{
	Super::Init(InConnection, InChIndex, CreateFlags);
	bCanQueueSendBunch = 1;
}

FPacketIdRange UQueuedActorChannel::SendBunch(FOutBunch* Bunch, bool bMerge)
{
	// If the channel hasn't been ack'ed open yet pass all bunches to default handler 
	if (OpenedLocally && OpenPacketId.First == INDEX_NONE)
	{
		return Super::SendBunch(Bunch, bMerge);
	}

	if (!ReliableBunchQueue.IsEmpty())
	{
		return QueueOrSendBunch(Bunch, bMerge);
	}

	/*
	 * Don't start queueing an unreliable bunch because it could be a call from ReplicateActor which requires a valid FPacketIdRange to be returned. 
	 * UActorChannel will not convert an unreliable bunch, regardless of size, to reliable if it will cause a reliable buffer overflow.
	 * Open bunches are passed through as is at the top of this function. Close bunches typically don't require packet tracking.
	 */
	if (Bunch->bReliable)
	{
		return QueueOrSendBunch(Bunch, bMerge);
	}

	// Let the regular SendBunch logic handle potential reliable buffer overflows for unreliable bunches if needed.
	FPacketIdRange PacketIdRange = Super::SendBunch(Bunch, bMerge);

	// If the unreliable bunch is split it may cause bPausedUntilReliableACK to be set. This channel is responsible for clearing it so we need to start ticking.
	if (bPausedUntilReliableACK)
	{
		Connection->StartTickingChannel(this);
	}

	return PacketIdRange;
}

void UQueuedActorChannel::Tick()
{
	Super::Tick();

	// Drain queued reliable bunches while the reliable buffer has capacity.
	while (!ReliableBunchQueue.IsEmpty() && !Closing)
	{
		FBunchQueueEntry& QueueEntry = ReliableBunchQueue.Poke();
		// Send as many full entries as possible.
		if (NumOutRec >= RELIABLE_BUFFER - QueueEntry.Bunches.Num())
		{
			break;
		}

		InternalSendBunches(QueueEntry);
		for (FOutBunch* EntryBunch : QueueEntry.Bunches)
		{
			delete EntryBunch;
		}

		ReliableBunchQueue.PopNoCheck();
	}

	// Free queue if it's empty.
	if (ReliableBunchQueue.IsEmpty())
	{
		ReliableBunchQueue.Empty();
	}

	if (bPausedUntilReliableACK)
	{
		if (ReliableBunchQueue.IsEmpty() && NumOutRec == 0)
		{
			bPausedUntilReliableACK = 0;
			UE_LOGF(LogNet, Verbose, "UQueuedActorChannel: bPausedUntilReliableACK is ending now that the bunch queue is empty and all reliable packets have been acked. %ls", *Describe());
		}
	}
}

bool UQueuedActorChannel::CanStopTicking() const
{
	// Continue ticking until the queue is empty and bPausedUntilReliableACK is cleared.
	return ReliableBunchQueue.IsEmpty() && !bPausedUntilReliableACK && Super::CanStopTicking();
}

bool UQueuedActorChannel::HasAcknowledgedAllReliableData() const
{
	if (!Super::HasAcknowledgedAllReliableData())
	{
		return false;
	}

	// If there are only unreliable bunches left to send then we're ok with closing this channel right now.
	for (SIZE_T It = 0, EndIt = ReliableBunchQueue.Count(); It < EndIt; ++It)
	{
		const FBunchQueueEntry& QueueEntry = ReliableBunchQueue.PeekAtOffsetNoCheck(It);
		for (const FOutBunch* Bunch : QueueEntry.Bunches)
		{
			if (Bunch->bReliable)
			{
				return false;
			}
		}
	}

	return true;
}

bool UQueuedActorChannel::CleanUp(const bool bForDestroy, EChannelCloseReason CloseReason)
{
	if (Super::CleanUp(bForDestroy, CloseReason))
	{
		EmptyReliableBunchQueue();
		return true;
	}

	return false;
}

FPacketIdRange UQueuedActorChannel::QueueOrSendBunch(FOutBunch* Bunch, bool bMerge)
{
	LLM_SCOPE_BYTAG(NetChannel);

	if (GMaxQueuedActorChannelBunches > 0 && (ReliableBunchQueue.Count() >= static_cast<SIZE_T>(GMaxQueuedActorChannelBunches)))
	{
		UE_LOGF(LogNet, Warning, "UQueuedActorChannel: Reliable bunch queue cap (%d) exceeded for actor '%ls' — closing connection.", GMaxQueuedActorChannelBunches, *GetNameSafe(Actor));

		Connection->SendCloseReason(ENetCloseResult::RPCReliableBufferOverflow);
		Connection->Close(ENetCloseResult::RPCReliableBufferOverflow);
		return FPacketIdRange();
	}

	// Log when we start queuing
	UE_CLOGF(ReliableBunchQueue.IsEmpty(), LogNet, VeryVerbose, "UQueuedActorChannel: Reliable buffer full (NumOutRec=%d) for actor '%ls' — queueing bunch.", NumOutRec, *GetNameSafe(Actor));

	FBunchQueueEntry QueueEntry;
	if (!Connection->IsInternalAck())
	{
		QueueEntry.Bunches = GetAdditionalRequiredBunches(*Bunch, EChannelGetAdditionalRequiredBunchesFlags::None);
		// Don't allow merging if we have export bunches.
		bMerge = bMerge && QueueEntry.Bunches.IsEmpty();
	}

	if (Connection->Driver->IsServer())
	{
		AppendMustBeMappedGuids(Bunch);
		// Don't allow merging if there are must be mapped GUIDs
		bMerge = bMerge && !Bunch->bHasMustBeMappedGUIDs;
	}

	const int64 MAX_SINGLE_BUNCH_SIZE_BITS = Connection->GetMaxSingleBunchSizeBits();
	// Don't allow merging if bunch needs splitting
	bMerge = bMerge && Bunch->GetNumBits() <= MAX_SINGLE_BUNCH_SIZE_BITS;

	// We go through the splitting path even if the bunch doesn't need splitting as we need a copy of it anyway.
	UE::Net::FOutBunchSplitter Splitter(MAX_SINGLE_BUNCH_SIZE_BITS);
	bool bShouldQueue = !ReliableBunchQueue.IsEmpty() || (NumOutRec >= RELIABLE_BUFFER - (Splitter.GetNumPartialBunches(*Bunch) + QueueEntry.Bunches.Num()));

	// Only split/copy bunch if we must.
	if (bShouldQueue || Bunch->GetNumBits() > MAX_SINGLE_BUNCH_SIZE_BITS)
	{
		Splitter.Split(Bunch, QueueEntry.Bunches);
	}
	else
	{
		QueueEntry.Bunches.Add(Bunch);
	}

	const int PartialBunchReliableThreshold = GetPartialBunchReliableThreshold();
	if ((PartialBunchReliableThreshold > 0) && (QueueEntry.Bunches.Num() >= PartialBunchReliableThreshold) && !Connection->IsInternalAck())
	{
		// Because we have the queue we can always set the bunch to reliable as desired. It has already been accounted for in the bShouldQueue calculations.
		// NOTE: This bunch cannot come from ReplicateActor as replication is paused as soon as the queue is created and we don't create the queue for an unreliable bunch.
		Bunch->bReliable = true;
	}

	// We currently do not support sending batches of more than RELIABLE_BUFFER number of bunches. It's more of a sanity check than anything else.
	if (Bunch->bReliable && QueueEntry.Bunches.Num() >= RELIABLE_BUFFER)
	{
		UE_LOGF(LogNet, Warning, "UQueuedActorChannel: Reliable bunch queue cap (%d) exceeded for actor '%ls' — closing connection.", GMaxQueuedActorChannelBunches, *GetNameSafe(Actor));

		// Bail out, we can't recover from this
		FString ErrorMsg = NSLOCTEXT("NetworkErrors", "ClientReliableBufferOverflow", "Outgoing reliable buffer overflow").ToString();

		Connection->SendCloseReason(ENetCloseResult::ReliableBufferOverflow);
		FNetControlMessage<NMT_Failure>::Send(Connection, ErrorMsg);
		Connection->FlushNet(true);
		Connection->Close(ENetCloseResult::ReliableBufferOverflow);

		return FPacketIdRange();
	}

	QueueEntry.bMerge = bMerge;
	UpdatePartialBunchesStateFromBunch(MakeArrayView(QueueEntry.Bunches), Bunch);

	if (bShouldQueue)
	{
		if (ReliableBunchQueue.IsEmpty())
		{
			// Need to start ticking this channel to be able to send the queued bunches.
			Connection->StartTickingChannel(this);
		}

		ReliableBunchQueue.Enqueue_GetRef() = MoveTemp(QueueEntry);
		// Actor replication requires valid packet IDs which we can't provide when queueing bunches.
		bPausedUntilReliableACK = 1;
		return FPacketIdRange();
	}
	else
	{
		FPacketIdRange PacketIdRange = InternalSendBunches(QueueEntry);
		for (FOutBunch* EntryBunch : QueueEntry.Bunches)
		{
			if (EntryBunch != Bunch)
			{
				delete EntryBunch;
			}
		}
		return PacketIdRange;
	}
}

FPacketIdRange UQueuedActorChannel::InternalSendBunches(FBunchQueueEntry& QueueEntry)
{
	UE_CLOGF((QueueEntry.Bunches.Num() > 1), LogNetPartialBunch, Log, "Sending %d Bunches. Channel: %d %ls", QueueEntry.Bunches.Num(), ChIndex, *Describe());
	const int32 PartialCount = QueueEntry.Bunches.Num();
	if (PartialCount == 1 && QueueEntry.bMerge)
	{
		FPacketIdRange PacketIdRange = TryMergeAndSendBunch(QueueEntry);
		if (PacketIdRange.First != INDEX_NONE)
		{
			return PacketIdRange;
		}
	}

	FOutBunch* OutBunch = nullptr;
	bool bMerge = false;
	FPacketIdRange PacketIdRange;
	for (int32 PartialNum = 0; PartialNum < PartialCount; ++PartialNum)
	{
		FOutBunch* NextBunch = QueueEntry.Bunches[PartialNum];
		FOutBunch* ThisOutBunch = PrepBunch(NextBunch, OutBunch, bMerge); // This handles queuing reliable bunches into the ack list

		if (UE_LOG_ACTIVE(LogNetPartialBunch,Verbose) && (PartialCount > 1)) // Don't want to call CRC unless we need to
		{
			UE_LOG(LogNetPartialBunch, Verbose, TEXT("	Bunch[%d]: Bytes: %" INT64_FMT " Bits: %" INT64_FMT " ChSequence: %d NetGUIDs: %d CustomExports: %d 0x%X"), PartialNum, ThisOutBunch->GetNumBytes(), ThisOutBunch->GetNumBits(), ThisOutBunch->ChSequence, ThisOutBunch->bHasPackageMapExports, ThisOutBunch->bPartialCustomExportsFinal, FCrc::MemCrc_DEPRECATED(ThisOutBunch->GetData(), ThisOutBunch->GetNumBytes()));
			UE_LOGF(LogNetPartialBunch, VeryVerbose, "	 %ls", *ThisOutBunch->GetDebugString());
		}

		// Update Packet Range
		int32 PacketId = SendRawBunch(ThisOutBunch, bMerge, GetTraceCollector(*NextBunch));
		if (PartialNum == 0)
		{
			PacketIdRange = FPacketIdRange(PacketId);
		}
		else
		{
			PacketIdRange.Last = PacketId;
		}

		// Update channel sequence count.
		Connection->LastOut = *ThisOutBunch;
		Connection->LastEnd	= FBitWriterMark(Connection->SendBuffer);
	}

	return PacketIdRange;
}

FPacketIdRange UQueuedActorChannel::TryMergeAndSendBunch(FBunchQueueEntry& QueueEntry)
{
	FOutBunch* Bunch = QueueEntry.Bunches[0];
	if (
		Connection->LastOut.ChIndex == Bunch->ChIndex
	&&	Connection->LastOut.bReliable == Bunch->bReliable // Don't merge bunches of different reliability, since for example a reliable RPC can cause a bunch with properties to become reliable, introducing unnecessary latency for the properties.
	&&	Connection->AllowMerge
	&&	Connection->LastEnd.GetNumBits()
	&&	Connection->LastEnd.GetNumBits()==Connection->SendBuffer.GetNumBits()
	&&	Connection->LastOut.GetNumBits() + Bunch->GetNumBits() <= Connection->GetMaxSingleBunchSizeBits())
	{
		// Merge.
		check(!Connection->LastOut.IsError());

#if UE_NET_TRACE_ENABLED
		if (FNetTraceCollector* TargetCollector = GetTraceCollector(Connection->LastOut))
		{
			// Inject trace events from the source bunch to the target bunch
			UE_NET_TRACE_EVENTS(TargetCollector, GetTraceCollector(*Bunch), Connection->LastOut);
		}
		else
		{
			SetTraceCollector(Connection->LastOut, GetTraceCollector(*Bunch));
			SetTraceCollector(*Bunch, nullptr);
		}
#endif

		Connection->LastOut.SerializeBits(Bunch->GetData(), Bunch->GetNumBits());
		Connection->LastOut.bOpen  |= Bunch->bOpen;
		Connection->LastOut.bClose |= Bunch->bClose;

		Connection->PopLastStart();
		Connection->Driver->OutBunches--;

		FOutBunch* OutBunch = Connection->LastOutBunch;
		Bunch = &Connection->LastOut;
		check(!Bunch->IsError());

		constexpr bool bMerge = true;
		FOutBunch* ThisOutBunch = UChannel::PrepBunch(Bunch, OutBunch, bMerge);
		int32 PacketId = UChannel::SendRawBunch(ThisOutBunch, bMerge, GetTraceCollector(*Bunch));
			
		// Update channel sequence count.
		Connection->LastOut = *ThisOutBunch;
		Connection->LastEnd	= FBitWriterMark(Connection->SendBuffer);

		return FPacketIdRange(PacketId);
	}

	return FPacketIdRange();
}

void UQueuedActorChannel::EmptyReliableBunchQueue()
{
	for (SIZE_T It = 0, EndIt = ReliableBunchQueue.Count(); It < EndIt; ++It)
	{
		FBunchQueueEntry& QueueEntry = ReliableBunchQueue.PokeAtOffsetNoCheck(It);
		for (FOutBunch* Bunch : QueueEntry.Bunches)
		{
			delete Bunch;
		}
	}

	ReliableBunchQueue.Empty();
}
