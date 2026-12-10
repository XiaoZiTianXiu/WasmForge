// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LiveDebugViewReplicator.h"

#include "Engine/ActorChannel.h"
#include "Engine/ChildConnection.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "LiveDebugViewJson.h"
#include "LiveDebugViewLog.h"
#include "LiveDebugViewResult.h"
#include "LiveDebugViewSendScheduler.h"
#include "LiveDebugViewSubsystem.h"
#include "Dom/JsonObject.h"
#include "Serialization/MemoryReader.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LiveDebugViewReplicator)

namespace UE::LiveDebugView::Private
{

/** Each reliable RPC uses a slot in the actor channel's reliable buffer (RELIABLE_BUFFER); overflowing it closes the connection. */
constexpr int32 MaxChunksPerDrain = 8;
constexpr int32 MaxOutstandingReliable = RELIABLE_BUFFER / 4;

TAutoConsoleVariable<int32> CVarMaxBytesPerSecondPerViewer(
	TEXT("LiveDebugView.MaxBytesPerSecondPerViewer"),
	32 * 1024,
	TEXT("Upper limit on debug view bytes per second sent to each client. Results that change faster are sent less often, never dropped mid-way."));

TAutoConsoleVariable<float> CVarConnectionShare(
	TEXT("LiveDebugView.ConnectionShare"),
	0.25f,
	TEXT("Fraction of each client connection's net speed that debug views may use, leaving the rest for gameplay."));

} // namespace UE::LiveDebugView::Private

ALiveDebugViewReplicator::ALiveDebugViewReplicator()
	: Scheduler(MakeUnique<UE::LiveDebugView::FSendScheduler>())
{
	bReplicates = true;
	bOnlyRelevantToOwner = true;
	bAlwaysRelevant = false;
	SetReplicatingMovement(false);
	SetNetUpdateFrequency(1.0f);
	NetPriority = 3.0f;
	PrimaryActorTick.bCanEverTick = false;
}

ALiveDebugViewReplicator::~ALiveDebugViewReplicator() = default;

APlayerController* ALiveDebugViewReplicator::GetOwningPlayerController() const
{
	return Cast<APlayerController>(GetOwner());
}

UNetConnection* ALiveDebugViewReplicator::GetNetConnection() const
{
	if (UNetConnection* Connection = Super::GetNetConnection())
	{
		return Connection;
	}
	// A client has exactly one connection, to the server, whichever controller its player is using right now.
	const UNetDriver* Driver = GetNetMode() == NM_Client ? GetNetDriver() : nullptr;
	return Driver != nullptr ? Driver->ServerConnection : nullptr;
}

void ALiveDebugViewReplicator::QueueResult(const FString& Id, TSharedRef<const UE::LiveDebugView::FSerializedPayload> Payload)
{
	Scheduler->SetPending(Id, MoveTemp(Payload));
}

void ALiveDebugViewReplicator::Flush(float DeltaTime, TFunctionRef<bool(const FString&)> IsActive)
{
	using namespace UE::LiveDebugView;

	const UNetConnection* Connection = GetNetConnection();
	double BytesPerSecond = FMath::Max(1024, Private::CVarMaxBytesPerSecondPerViewer.GetValueOnGameThread());
	if (Connection != nullptr && Connection->CurrentNetSpeed > 0)
	{
		BytesPerSecond = FMath::Min(BytesPerSecond, Connection->CurrentNetSpeed * FMath::Clamp(Private::CVarConnectionShare.GetValueOnGameThread(), 0.05f, 1.0f));
	}
	Scheduler->AddBudget(BytesPerSecond, DeltaTime);

	Scheduler->RemoveInactive(IsActive);
	for (auto It = WarnedTooLarge.CreateIterator(); It; ++It)
	{
		if (!IsActive(*It))
		{
			It.RemoveCurrent();
		}
	}

	// Gameplay replication already filled this frame's bandwidth; queuing or sending more would only grow the backlog.
	if (Connection != nullptr && !Connection->IsNetReady())
	{
		return;
	}

	TArray<FString> TooLarge;
	Scheduler->QueuePending(GetWorld()->GetRealTimeSeconds(), &TooLarge);
	for (const FString& Id : TooLarge)
	{
		// Once per id: a view that stays too large is dropped again at its evaluation rate.
		bool bAlreadyWarned = false;
		WarnedTooLarge.Add(Id, &bAlreadyWarned);
		UE_CLOGF(!bAlreadyWarned, LogLiveDebugView, Warning, "Not sending '%ls': it's over the %d byte limit", *Id, FSendScheduler::ChunkSize * FSendScheduler::MaxChunksPerPayload);
	}

	DrainChunks();
}

void ALiveDebugViewReplicator::DrainChunks()
{
	using namespace UE::LiveDebugView;

	UNetConnection* Connection = GetNetConnection();
	// A split-screen player's child connection sends through its parent, which holds the actor channels.
	if (UChildConnection* Child = Connection != nullptr ? Connection->GetUChildConnection() : nullptr)
	{
		Connection = Child->GetParentConnection();
	}
	// The budget limits the burst; without Iris the channel's outstanding reliable count is also capped.
	const UActorChannel* Channel = Connection != nullptr ? Connection->FindActorChannelRef(this) : nullptr;

	const double Now = GetWorld()->GetRealTimeSeconds();
	FOutgoingChunk Chunk;
	for (int32 Sent = 0; Sent < Private::MaxChunksPerDrain; ++Sent)
	{
		// Rechecked per chunk: each one sent uses up the connection's room for this frame.
		if (Connection != nullptr && !Connection->IsNetReady())
		{
			break;
		}
		if (Channel != nullptr && Channel->NumOutRec >= Private::MaxOutstandingReliable)
		{
			break;
		}
		if (!Scheduler->PopChunk(Now, Chunk))
		{
			break;
		}
		switch (Chunk.Kind)
		{
		case EOutgoingKind::Removal:
			ClientRemoveResult(Chunk.Id);
			break;
		case EOutgoingKind::Response:
			ClientResponseChunk(static_cast<int32>(Chunk.Number), Chunk.Index, Chunk.Count, Chunk.Data);
			break;
		default:
			ClientReceiveChunk(Chunk.Id, Chunk.Number, Chunk.Index, Chunk.Count, Chunk.Data);
			break;
		}
		TotalBytesSent += Chunk.Data.Num();
	}
}

void ALiveDebugViewReplicator::ClientReceiveChunk_Implementation(const FString& Id, uint32 Sequence, int32 ChunkIndex, int32 ChunkCount, const TArray<uint8>& Data)
{
	using namespace UE::LiveDebugView;

	if (ChunkCount <= 0 || ChunkCount > FSendScheduler::MaxChunksPerPayload || ChunkIndex < 0 || ChunkIndex >= ChunkCount)
	{
		return;
	}

	// Reliable RPCs arrive in order, so a new sequence always means the previous one finished or was superseded.
	FIncomingResult& Incoming = IncomingResults.FindOrAdd(Id);
	if (Incoming.Sequence != Sequence || Incoming.Chunks.IsEmpty())
	{
		Incoming.Sequence = Sequence;
		Incoming.ReceivedChunks = 0;
		Incoming.Chunks.Reset();
		Incoming.Chunks.SetNum(ChunkCount);
	}
	if (Incoming.Chunks.Num() != ChunkCount)
	{
		return;
	}

	Incoming.Chunks[ChunkIndex] = Data;
	if (++Incoming.ReceivedChunks < ChunkCount)
	{
		return;
	}

	TArray<uint8> Payload;
	for (const TArray<uint8>& Chunk : Incoming.Chunks)
	{
		Payload.Append(Chunk);
	}
	IncomingResults.Remove(Id);

	ULiveDebugViewSubsystem* Subsystem = GetLocalSubsystem();
	if (Subsystem == nullptr || !Subsystem->ClaimLocalReplicator(*this))
	{
		return;
	}

	FViewResult Result;
	FMemoryReader Reader(Payload);
	SerializeDrawable(Reader, Result);
	if (Reader.IsError())
	{
		// Not acked, so the server sends it again after its ack timeout. Warn once; a version mismatch fails every time.
		UE_CLOGF(!bLoggedUnreadableResult, LogLiveDebugView, Warning, "Couldn't read replicated result '%ls' (%d bytes); is the server running a different build?", *Id, Payload.Num());
		bLoggedUnreadableResult = true;
		return;
	}
	ServerAck(Id, Sequence);
	Subsystem->SetReplicatedResult(Id, MoveTemp(Result));
}

void ALiveDebugViewReplicator::ClientRemoveResult_Implementation(const FString& Id)
{
	IncomingResults.Remove(Id);
	ULiveDebugViewSubsystem* Subsystem = GetLocalSubsystem();
	if (Subsystem != nullptr && Subsystem->ClaimLocalReplicator(*this))
	{
		Subsystem->RemoveReplicatedResult(Id);
	}
}

bool ALiveDebugViewReplicator::HasResult(const FString& Id) const
{
	return Scheduler->HasResult(Id);
}

void ALiveDebugViewReplicator::BeginPlay()
{
	Super::BeginPlay();

	if (GetNetMode() == NM_Client)
	{
		if (ULiveDebugViewSubsystem* Subsystem = GetLocalSubsystem())
		{
			// Split-screen: only the first player's replicator replaces the current one, so a second player's can't take over.
			const APlayerController* OwningController = GetOwningPlayerController();
			if (OwningController == nullptr || OwningController == GetWorld()->GetFirstPlayerController())
			{
				Subsystem->SetLocalReplicator(this);
			}
			else
			{
				Subsystem->ClaimLocalReplicator(*this);
			}
		}
	}
}

void ALiveDebugViewReplicator::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GetNetMode() == NM_Client)
	{
		if (ULiveDebugViewSubsystem* Subsystem = GetLocalSubsystem())
		{
			Subsystem->ReleaseLocalReplicator(*this);
		}
	}
	Super::EndPlay(EndPlayReason);
}

void ALiveDebugViewReplicator::ServerAck_Implementation(const FString& Id, uint32 Sequence)
{
	Scheduler->Acknowledge(Id, Sequence);
}

void ALiveDebugViewReplicator::ServerRequest_Implementation(int32 RequestId, const FString& Operation, const FString& ParamsJson)
{
	using namespace UE::LiveDebugView;

	TSharedPtr<FJsonObject> Response;
	TSharedPtr<FJsonObject> Params;
	ULiveDebugViewSubsystem* Subsystem = GetLocalSubsystem();

	APlayerController* Requester = GetOwningPlayerController();
	const bool bCheatsAllowed = ULiveDebugViewSubsystem::IsAllowedLiveDebugView(Requester);

	if (!Scheduler->CanAcceptRequest())
	{
		// Not run: the player already has replies waiting to go out.
		if (!Scheduler->QueueBusyResponse(RequestId))
		{
			UE_LOGF(LogLiveDebugView, Warning, "Dropped forwarded request %d from %ls: too many replies already waiting", RequestId, *GetNameSafe(GetOwner()));
		}
		DrainChunks();
		return;
	}

	if (!ULiveDebugViewSubsystem::AreClientRequestsAllowed())
	{
		Response = MakeErrorResponse(TEXT("This server doesn't accept forwarded Live Debug View requests (LiveDebugView.AllowClientRequests 0)"));
	}
	else if (!bCheatsAllowed)
	{
		Response = MakeErrorResponse(TEXT("This server only accepts Live Debug View requests from players allowed to use cheats. Enable cheats for this player."));
	}
	else if (Subsystem == nullptr)
	{
		Response = MakeErrorResponse(TEXT("The server has no Live Debug View subsystem for this world"));
	}
	else if (ParamsJson.Len() > GetMaxRequestLength(ParamsJson))
	{
		Response = MakeErrorResponse(FString::Printf(TEXT("Request is %d characters; the limit is %d"), ParamsJson.Len(), GetMaxRequestLength(ParamsJson)));
	}
	else if (Params = ParseJson(ParamsJson); !Params.IsValid())
	{
		Response = MakeErrorResponse(TEXT("Request parameters weren't valid JSON"));
	}
	else
	{
		Response = Subsystem->ExecuteRequest(Operation, *Params, Requester);
	}

	const FTCHARToUTF8 Utf8(*JsonToString(*Response));
	Scheduler->QueueResponse(RequestId, TConstArrayView<uint8>(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length()));
	DrainChunks();
}

void ALiveDebugViewReplicator::ClientResponseChunk_Implementation(int32 RequestId, int32 ChunkIndex, int32 ChunkCount, const TArray<uint8>& Data)
{
	using namespace UE::LiveDebugView;

	if (ChunkCount <= 0 || ChunkCount > FSendScheduler::MaxChunksPerPayload || ChunkIndex < 0 || ChunkIndex >= ChunkCount)
	{
		return;
	}

	FIncomingResult& Incoming = IncomingResponses.FindOrAdd(RequestId);
	if (Incoming.Chunks.Num() != ChunkCount)
	{
		Incoming.ReceivedChunks = 0;
		Incoming.Chunks.Reset();
		Incoming.Chunks.SetNum(ChunkCount);
	}
	Incoming.Chunks[ChunkIndex] = Data;
	if (++Incoming.ReceivedChunks < ChunkCount)
	{
		return;
	}

	TArray<uint8> Utf8;
	for (const TArray<uint8>& Chunk : Incoming.Chunks)
	{
		Utf8.Append(Chunk);
	}
	IncomingResponses.Remove(RequestId);

	const FUTF8ToTCHAR Converted(reinterpret_cast<const UTF8CHAR*>(Utf8.GetData()), Utf8.Num());
	if (ULiveDebugViewSubsystem* Subsystem = GetLocalSubsystem())
	{
		Subsystem->OnForwardedResponse(RequestId, FString::ConstructFromPtrSize(Converted.Get(), Converted.Length()));
	}
}

ULiveDebugViewSubsystem* ALiveDebugViewReplicator::GetLocalSubsystem() const
{
	const UWorld* World = GetWorld();
	return World != nullptr ? World->GetSubsystem<ULiveDebugViewSubsystem>() : nullptr;
}
