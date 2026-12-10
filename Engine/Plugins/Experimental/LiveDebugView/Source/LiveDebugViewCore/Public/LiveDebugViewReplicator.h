// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "GameFramework/Info.h"
#include "Misc/CString.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

#include "LiveDebugViewReplicator.generated.h"

class APlayerController;
class UNetConnection;
class ULiveDebugViewSubsystem;

namespace UE::LiveDebugView
{
class FSendScheduler;
struct FSerializedPayload;

/** Longest pure-ANSI forwarded request ParamsJson, in characters; Iris sends strings of up to 65534 bytes plus a terminator. */
constexpr int32 MaxRequestLength = 65534;

/** Longest ParamsJson with other characters; Iris reserves three bytes per character, terminator included, for those. */
constexpr int32 MaxNonAnsiRequestLength = 65535 / 3 - 1;

/** The longest forwarded request that fits its RPC, in characters, given what ParamsJson contains. */
inline int32 GetMaxRequestLength(const FString& ParamsJson)
{
	return FCString::IsPureAnsi(*ParamsJson, ParamsJson.Len()) ? MaxRequestLength : MaxNonAnsiRequestLength;
}
}

/**
 * Per-client actor, owned by a remote PlayerController, that sends its debug view results as chunked reliable RPCs.
 * Also runs requests the client forwards with ServerRequest as that player and returns the JSON response in chunks.
 */
UCLASS(MinimalAPI, NotPlaceable, Transient)
class ALiveDebugViewReplicator : public AInfo
{
	GENERATED_BODY()

public:
	ALiveDebugViewReplicator();
	virtual ~ALiveDebugViewReplicator() override;

	/** Server: the latest serialized result for Id, replacing any not yet sent. */
	void QueueResult(const FString& Id, TSharedRef<const UE::LiveDebugView::FSerializedPayload> Payload);

	/** Server: whether Id has been queued for this client, or sent to it, and not removed since. */
	bool HasResult(const FString& Id) const;

	/** Server: sends queued results that changed and removals of ids IsActive no longer accepts, within budget. */
	void Flush(float DeltaTime, TFunctionRef<bool(const FString&)> IsActive);

	APlayerController* GetOwningPlayerController() const;

	/** The owner's connection, or on a client the server connection; still valid while the debug camera has the local player. */
	virtual UNetConnection* GetNetConnection() const override;

	/** Bytes of result and response chunks actually sent, not just queued. */
	int64 GetBytesSent() const
	{
		return TotalBytesSent;
	}

	UFUNCTION(Client, Reliable)
	void ClientReceiveChunk(const FString& Id, uint32 Sequence, int32 ChunkIndex, int32 ChunkCount, const TArray<uint8>& Data);

	UFUNCTION(Client, Reliable)
	void ClientRemoveResult(const FString& Id);

	UFUNCTION(Server, Reliable)
	void ServerAck(const FString& Id, uint32 Sequence);

	UFUNCTION(Server, Reliable)
	void ServerRequest(int32 RequestId, const FString& Operation, const FString& ParamsJson);

	UFUNCTION(Client, Reliable)
	void ClientResponseChunk(int32 RequestId, int32 ChunkIndex, int32 ChunkCount, const TArray<uint8>& Data);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FIncomingResult
	{
		uint32 Sequence = 0;
		int32 ReceivedChunks = 0;
		TArray<TArray<uint8>> Chunks;
	};

	ULiveDebugViewSubsystem* GetLocalSubsystem() const;

	/** Sends queued chunks while the connection and actor channel have room for more reliable traffic. */
	void DrainChunks();

	TUniquePtr<UE::LiveDebugView::FSendScheduler> Scheduler;
	int64 TotalBytesSent = 0;

	TMap<FString, FIncomingResult> IncomingResults;
	TMap<int32, FIncomingResult> IncomingResponses;
	bool bLoggedUnreadableResult = false;
	TSet<FString> WarnedTooLarge;
};
