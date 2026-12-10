// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Engine/ActorChannel.h"
#include "Net/Core/Misc/ResizableCircularQueue.h"
#include "QueuedActorChannel.generated.h"

/**
 * An actor channel variant that queues outgoing bunches when the reliable buffer is full instead of immediately closing the connection.
 * Queue capacity is governed by net.MaxQueuedActorChannelBunches. When the cap is exceeded the connection is closed with RPCReliableBufferOverflow.
 */
UCLASS(Transient, MinimalAPI)
class UQueuedActorChannel : public UActorChannel
{
	GENERATED_BODY()

public:
	ENGINE_API UQueuedActorChannel(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

protected:
	//~ Begin UChannel Interface
	ENGINE_API virtual void Init(UNetConnection* InConnection, int32 InChIndex, EChannelCreateFlags CreateFlags) override;
	ENGINE_API virtual FPacketIdRange SendBunch(FOutBunch* Bunch, bool bMerge) override;
	ENGINE_API virtual void Tick() override;
	ENGINE_API virtual bool CanStopTicking() const override;
	ENGINE_API virtual bool HasAcknowledgedAllReliableData() const override;
	ENGINE_API virtual bool CleanUp( const bool bForDestroy, EChannelCloseReason CloseReason ) override;
	//~ End UChannel Interface

private:
	struct FBunchQueueEntry
	{
		TArray<FOutBunch*> Bunches;
		bool bMerge = false;
	};

	/**
	 * Queues or sends a bunch. Current AdditionalRequiredBunches and MustBeMappedGuids will be added.
	 * Closes the connection with RPCReliableBufferOverflow if the queue cap is exceeded.
	 */
	FPacketIdRange QueueOrSendBunch(FOutBunch* Bunch, bool bMerge);

	/** Send bunches */
	FPacketIdRange InternalSendBunches(FBunchQueueEntry& QueueEntry);

	/** Try merging bunch and send it. Returns a valid packet range if it succeeds. */
	FPacketIdRange TryMergeAndSendBunch(FBunchQueueEntry& QueueEntry);

	/** Deletes all bunches in each entry of the queue and then empties it */
	void EmptyReliableBunchQueue();

	/** Queued outgoing bunches to avoid reliable buffer overflow. Anything trying to be sent will be queued when the queue isn't empty. Drained in Tick() as ACKs free up slots. */
	TResizableCircularQueue<FBunchQueueEntry> ReliableBunchQueue;
};
