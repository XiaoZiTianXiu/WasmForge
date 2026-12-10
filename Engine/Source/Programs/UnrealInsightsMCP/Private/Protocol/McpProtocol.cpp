// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "McpProtocol.h"
#include "TraceSession.h"
#include "McpTools.h"
#include "McpToolRegistry.h"
#include "McpMetaTools.h"
#include "UnrealInsightsMCP.h"

#include "Async/TaskGraphInterfaces.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Math/NumericLimits.h"
#include "Misc/Char.h"
#include "Misc/CString.h"
#include "HAL/Thread.h"
#include "Misc/ScopeLock.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"
#include "Tasks/Task.h"

#include <iostream>
#include <string>
#include <stdio.h>

/** A client of FMcpServer: a connection plus the settings it brought. */
class FMcpClient
{
public:
	FMcpClient(uint32 InId, const TSharedRef<IMcpConnection>& InConnection, const FMcpClientInfo& InInfo)
		: Id(InId)
		, Connection(InConnection)
		, Info(InInfo)
	{
	}

	const uint32 Id;
	const TSharedRef<IMcpConnection> Connection;
	const FMcpClientInfo Info;

	// Guarded by FMcpServer::InputLock.
	bool bInputClosed = false;
	// Its messages in FMcpServer::PendingMessages, and their lines' UTF-8 bytes; guarded by FMcpServer::InputLock.
	int32 NumQueued = 0;
	int64 QueuedBytes = 0;
	// Whether a refused request was logged since the client's queue was last within its limits.
	bool bRefusalLogged = false;
};

namespace
{
	// How long the pump loop sleeps when no message is queued. A queued message wakes it at once,
	// so this only bounds how often the GameThread queue and the core ticker run while idle.
	constexpr uint32 IdlePumpIntervalMs = 50;

	/** Stdout of single-process mode. */
	class FStdioConnection final : public IMcpConnection
	{
	public:
		virtual bool WriteLine(const FString& Line) override
		{
			return WriteStdoutLine(Line);
		}

		virtual void Close() override
		{
		}
	};
}

EToolVisibility ResolveToolVisibilityFromEnv()
{
	// Absent/empty => ToolSearch; an affirmative value ("1"/"true"/"on"/"yes", case-insensitive) => Eager.
	// Trimmed: a stray space (`set VAR = 1`) would otherwise fall through to tool-search.
	const FString Value = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREAL_INSIGHTS_MCP_EAGER_TOOLS")).TrimStartAndEnd();
	if (Value.Equals(TEXT("1"))
		|| Value.Equals(TEXT("true"), ESearchCase::IgnoreCase)
		|| Value.Equals(TEXT("on"), ESearchCase::IgnoreCase)
		|| Value.Equals(TEXT("yes"), ESearchCase::IgnoreCase))
	{
		return EToolVisibility::Eager;
	}
	return EToolVisibility::ToolSearch;
}

FString FMcpSessionLimits::Describe() const
{
	const FString Count = MaxSessions > 0 ? FString::Printf(TEXT("%d traces"), MaxSessions) : FString(TEXT("no cap by count"));
	if (MaxMemoryBytes == 0)
	{
		return Count + TEXT(", no cap by memory");
	}
	const uint64 TotalPhysical = FPlatformMemory::GetConstants().TotalPhysical;
	const uint64 Percent = TotalPhysical > 0 ? (MaxMemoryBytes * 100 + TotalPhysical / 2) / TotalPhysical : 0;
	return FString::Printf(TEXT("%s, %llu MB resident (%llu%% of the physical memory)"),
		*Count, static_cast<unsigned long long>(MaxMemoryBytes >> 20), static_cast<unsigned long long>(Percent));
}

FMcpSessionLimits ReadSessionLimitsFromEnv()
{
	FMcpSessionLimits Limits;
	const FString MaxSessions = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREAL_INSIGHTS_MCP_MAX_SESSIONS")).TrimStartAndEnd();
	if (!MaxSessions.IsEmpty() && MaxSessions.IsNumeric())
	{
		Limits.MaxSessions = FMath::Max(0, FCString::Atoi(*MaxSessions));
	}
	// An absolute memory cap wins over a relative one; without either, half of the physical memory.
	const uint64 TotalPhysical = FPlatformMemory::GetConstants().TotalPhysical;
	const FString MaxMemoryMb = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREAL_INSIGHTS_MCP_MAX_MEMORY_MB")).TrimStartAndEnd();
	const FString MaxMemoryPercent = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREAL_INSIGHTS_MCP_MAX_MEMORY_PERCENT")).TrimStartAndEnd();
	if (!MaxMemoryMb.IsEmpty() && MaxMemoryMb.IsNumeric())
	{
		Limits.MaxMemoryBytes = static_cast<uint64>(FMath::Max<int64>(0, FCString::Atoi64(*MaxMemoryMb))) << 20;
	}
	else if (!MaxMemoryPercent.IsEmpty() && MaxMemoryPercent.IsNumeric())
	{
		const uint64 Percent = static_cast<uint64>(FMath::Clamp<int64>(FCString::Atoi64(*MaxMemoryPercent), 0, 100));
		Limits.MaxMemoryBytes = TotalPhysical / 100 * Percent;
	}
	else
	{
		Limits.MaxMemoryBytes = TotalPhysical / 2;
	}
	return Limits;
}

bool IsSameRequestId(const FJsonValue& A, const FJsonValue& B)
{
	// FJsonValue::CompareEqual is not usable: it compares strings case-insensitively.
	if (A.Type != B.Type)
	{
		return false;
	}
	switch (A.Type)
	{
	case EJson::String:
		return A.AsString().Equals(B.AsString(), ESearchCase::CaseSensitive);
	case EJson::Number:
		return A.AsNumber() == B.AsNumber();
	default:
		return false;
	}
}

TSharedRef<FJsonObject> MakeInitializeResult()
{
	TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
	// 2025-06-18 (annotations / structuredContent semantics) matches Epic's framework target.
	Result->SetStringField(TEXT("protocolVersion"), McpProtocolVersion);

	TSharedPtr<FJsonObject> ServerInfo = MakeShared<FJsonObject>();
	ServerInfo->SetStringField(TEXT("name"), TEXT("UnrealInsightsMCP"));
	ServerInfo->SetStringField(TEXT("version"), McpServerVersion);
	Result->SetObjectField(TEXT("serverInfo"), ServerInfo);

	TSharedPtr<FJsonObject> Capabilities = MakeShared<FJsonObject>();
	Capabilities->SetObjectField(TEXT("tools"), MakeShared<FJsonObject>());
	Result->SetObjectField(TEXT("capabilities"), Capabilities);
	return Result;
}

FString SerializeMessage(const TSharedRef<FJsonObject>& Message)
{
	// MCP's stdio transport requires exactly one JSON-RPC message per line.
	// UE's default TJsonWriter uses TPrettyJsonPrintPolicy (indented, multi-line),
	// which breaks that invariant. We explicitly select the condensed policy.
	FString OutputString;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutputString);
	FJsonSerializer::Serialize(Message, Writer, /*bCloseWriter=*/true);
	return OutputString;
}

TSharedRef<FJsonObject> MakeErrorResponse(const TSharedPtr<FJsonValue>& Id, int32 Code, const FString& Message)
{
	TSharedRef<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
	Response->SetField(TEXT("id"), Id.IsValid() ? Id : MakeShared<FJsonValueNull>());

	TSharedPtr<FJsonObject> Error = MakeShared<FJsonObject>();
	Error->SetNumberField(TEXT("code"), Code);
	Error->SetStringField(TEXT("message"), Message);
	Response->SetObjectField(TEXT("error"), Error);
	return Response;
}

FMcpServer::FMcpServer(EMcpServerMode InMode, double InConversationGraceSeconds, const FMcpSessionLimits& InLimits)
	: Mode(InMode)
	, ConversationGraceSeconds(InConversationGraceSeconds)
	, Limits(InLimits)
	, LastTickSeconds(FPlatformTime::Seconds())
{
}

FMcpServer::~FMcpServer() = default;

TSharedRef<FMcpClient> FMcpServer::AddClient(const TSharedRef<IMcpConnection>& Connection, const FMcpClientInfo& Info)
{
	TSharedRef<FMcpClient> Client = MakeShared<FMcpClient>(NextClientId++, Connection, Info);
	{
		FScopeLock Lock(&InputLock);
		NewClients.Add(Client);
		++NumClients;
	}
	InputEvent->Trigger();
	return Client;
}

void FMcpServer::ReceiveLine(const TSharedRef<FMcpClient>& Client, const FString& Line)
{
	if (Line.TrimStartAndEnd().IsEmpty())
	{
		return;
	}

	FInputMessage Message;
	Message.Client = Client;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Line);
	if (FJsonSerializer::Deserialize(Reader, Message.Request) && Message.Request.IsValid())
	{
		// Handled here rather than queued: the main thread is busy with the request it names.
		FString Method;
		if (Message.Request->TryGetStringField(TEXT("method"), Method) &&
			Method == TEXT("notifications/cancelled"))
		{
			CancelRequest(Client, *Message.Request);
			return;
		}
		Message.Id = Message.Request->TryGetField(TEXT("id"));
	}
	else
	{
		Message.Request.Reset();
	}

	// In UTF-8 bytes, as the client sent the line.
	const int64 LineBytes = FPlatformString::ConvertedLength<UTF8CHAR>(*Line, Line.Len());
	int32 NumQueued = 0;
	int64 QueuedBytes = 0;
	bool bLogRefusal = false;
	{
		FScopeLock Lock(&InputLock);
		// The daemon's clients share it, so each one's queue is bounded. The single-process server's one client is the
		// host that started it, and a refusal written to stdout from this thread would stop it reading stdin for as long
		// as the host does not read stdout.
		if (Mode == EMcpServerMode::SingleProcess ||
			(Client->NumQueued < MaxQueuedRequestsPerClient && Client->QueuedBytes + LineBytes <= MaxQueuedRequestBytesPerClient))
		{
			Message.LineBytes = LineBytes;
			++Client->NumQueued;
			Client->QueuedBytes += LineBytes;
			Client->bRefusalLogged = false;
			PendingMessages.Add(MoveTemp(Message));
			InputEvent->Trigger();
			return;
		}
		NumQueued = Client->NumQueued;
		QueuedBytes = Client->QueuedBytes;
		bLogRefusal = !Client->bRefusalLogged;
		Client->bRefusalLogged = true;
	}

	// Refused: the main thread is still busy with this client's earlier requests.
	if (bLogRefusal)
	{
		McpLog(FString::Printf(TEXT("[%s] %d requests (%lld KB) queued, the most a client may queue; refusing its requests until some are answered"),
			*Client->Info.Name, NumQueued, QueuedBytes / 1024));
	}
	if (Message.Id.IsValid())
	{
		Client->Connection->WriteLine(SerializeMessage(MakeErrorResponse(Message.Id, -32000, FString::Printf(
			TEXT("Server busy: %d earlier requests of this client are queued (at most %d, and %lld MB); send this one again once some are answered"),
			NumQueued, MaxQueuedRequestsPerClient, MaxQueuedRequestBytesPerClient / (1024 * 1024)))));
	}
	else if (!Message.Request.IsValid())
	{
		// As HandleMessage answers an unparsable line it dequeues.
		Client->Connection->WriteLine(SerializeMessage(MakeErrorResponse(nullptr, -32700, TEXT("Parse error"))));
	}
}

void FMcpServer::ForgetQueued(const FInputMessage& Message)
{
	--Message.Client->NumQueued;
	Message.Client->QueuedBytes -= Message.LineBytes;
}

void FMcpServer::CloseClientInput(const TSharedRef<FMcpClient>& Client)
{
	{
		FScopeLock Lock(&InputLock);
		Client->bInputClosed = true;
	}
	InputEvent->Trigger();
}

void FMcpServer::CancelRequest(const TSharedRef<FMcpClient>& Client, const FJsonObject& Notification)
{
	TSharedPtr<FJsonValue> RequestId;
	const TSharedPtr<FJsonObject>* Params = nullptr;
	if (Notification.TryGetObjectField(TEXT("params"), Params))
	{
		RequestId = (*Params)->TryGetField(TEXT("requestId"));
	}
	if (!RequestId.IsValid())
	{
		McpLog(FString::Printf(TEXT("[%s] Notification: notifications/cancelled without a requestId; ignored"), *Client->Info.Name));
		return;
	}

	// Ids are per client: another client may use the same ones.
	const auto IsCancelledRequest = [&RequestId, &Client](const TSharedPtr<FMcpClient>& RequestClient, const TSharedPtr<FJsonValue>& Id)
	{
		return RequestClient == Client && Id.IsValid() && IsSameRequestId(*Id, *RequestId);
	};

	const TCHAR* Outcome = TEXT("no such request queued or running; ignored");
	{
		FScopeLock Lock(&InputLock);
		if (RunningRequestToken && IsCancelledRequest(RunningClient, RunningRequestId))
		{
			RunningRequestToken->Cancel();
			Outcome = TEXT("cancelled the running request");
		}
		else if (PendingMessages.RemoveAll([&IsCancelledRequest](const FInputMessage& Pending)
			{
				if (!IsCancelledRequest(Pending.Client, Pending.Id))
				{
					return false;
				}
				ForgetQueued(Pending);
				return true;
			}) > 0)
		{
			Outcome = TEXT("dropped the queued request");
		}
	}

	FString RequestIdText;
	RequestId->TryGetString(RequestIdText);
	McpLog(FString::Printf(TEXT("[%s] Notification: notifications/cancelled for request %s: %s"), *Client->Info.Name, *RequestIdText, Outcome));
}

void FMcpServer::Pump(uint32 WaitMs)
{
	// The main thread is attached as GameThread: run work queued for it, and the core ticker.
	FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
	const double NowSeconds = FPlatformTime::Seconds();
	FTSTicker::GetCoreTicker().Tick(static_cast<float>(NowSeconds - LastTickSeconds));
	LastTickSeconds = NowSeconds;

	TArray<TSharedRef<FMcpClient>> AddedClients;
	TArray<TSharedRef<FMcpClient>> FinishedClients;
	FInputMessage Message;
	bool bHasMessage = false;
	UE::Tasks::FCancellationToken CancellationToken;
	{
		// One lock for all three steps, so a client's first message is never handled before the client is registered.
		FScopeLock Lock(&InputLock);
		AddedClients = MoveTemp(NewClients);

		const auto IsFinished = [this](const TSharedRef<FMcpClient>& Client)
		{
			return Client->bInputClosed
				&& !PendingMessages.ContainsByPredicate([&Client](const FInputMessage& Pending) { return Pending.Client == Client; });
		};
		for (const TSharedRef<FMcpClient>& Client : Clients)
		{
			if (IsFinished(Client))
			{
				FinishedClients.Add(Client);
			}
		}
		for (const TSharedRef<FMcpClient>& Client : AddedClients)
		{
			if (IsFinished(Client))
			{
				FinishedClients.Add(Client);
			}
		}

		if (PendingMessages.Num() > 0)
		{
			Message = MoveTemp(PendingMessages[0]);
			PendingMessages.RemoveAt(0);
			ForgetQueued(Message);
			bHasMessage = true;
			// Under the same lock as the dequeue, so a cancel finds the request either queued or running.
			RunningClient = Message.Client;
			RunningRequestId = Message.Id;
			RunningRequestToken = &CancellationToken;
		}
	}

	for (const TSharedRef<FMcpClient>& Client : AddedClients)
	{
		Clients.Add(Client);
		++Conversations.FindOrAdd(Client->Info.ConversationKey).NumClients;
	}
	for (const TSharedRef<FMcpClient>& Client : FinishedClients)
	{
		Clients.Remove(Client);
		FConversation& Conversation = Conversations.FindChecked(Client->Info.ConversationKey);
		if (--Conversation.NumClients == 0)
		{
			Conversation.IdleSinceSeconds = NowSeconds;
		}
		Client->Connection->Close();
		--NumClients;
	}
	ExpireConversations();

	if (!bHasMessage)
	{
		InputEvent->Wait(WaitMs);
		return;
	}

	{
		UE::Tasks::FCancellationTokenScope CancellationScope(CancellationToken);
		HandleMessage(Message);
	}

	FScopeLock Lock(&InputLock);
	RunningClient.Reset();
	RunningRequestId.Reset();
	RunningRequestToken = nullptr;
}

void FMcpServer::ExpireConversations()
{
	if (ConversationGraceSeconds < 0.0)
	{
		return;
	}

	const double NowSeconds = FPlatformTime::Seconds();
	for (auto It = Conversations.CreateIterator(); It; ++It)
	{
		const FConversation& Conversation = It.Value();
		if (Conversation.NumClients == 0 && NowSeconds - Conversation.IdleSinceSeconds >= ConversationGraceSeconds)
		{
			if (!Conversation.CurrentSessionId.IsEmpty())
			{
				McpLog(FString::Printf(TEXT("Conversation '%s' let go of trace session %s: no client for %.0f s"), *It.Key(), *Conversation.CurrentSessionId, ConversationGraceSeconds));
			}
			It.RemoveCurrent();
		}
	}

	// A trace that no conversation (live, or within its grace) holds as its current one goes once no call has used
	// it for the grace: a conversation that opened another trace, or that is gone, may still name it by session_id.
	TArray<FString> Expired;
	for (const TPair<FString, FTraceSessionEntry>& Entry : Sessions)
	{
		if (!IsHeldAsCurrent(Entry.Key, /*bLiveOnly*/ false)
			&& NowSeconds - Entry.Value.LastUsedSeconds >= ConversationGraceSeconds)
		{
			Expired.Add(Entry.Key);
		}
	}
	for (const FString& Id : Expired)
	{
		FreeSession(Id, FString::Printf(TEXT("no conversation used it for %.0f s"), ConversationGraceSeconds));
	}
	if (Expired.Num() > 0)
	{
		// As trace_close does: the allocator keeps freed pages, and the daemon may stay up for other chats.
		FMemory::Trim(/*bTrimThreadCaches*/ true);
	}
}

FString FMcpServer::OpenSession(
	const FString& WorkspaceKey, const FString& ConversationKey, TArray<FMcpEvictedSession>& OutEvicted)
{
	const FString Id = FString::Printf(TEXT("s%d"), NextSessionNumber++);
	FTraceSessionEntry& Entry = Sessions.Add(Id);
	Entry.Session = MakeUnique<FInsightsTraceSession>();
	Entry.WorkspaceKey = WorkspaceKey;
	Entry.OwnerConversationKey = ConversationKey;
	Entry.OpenedSeconds = FPlatformTime::Seconds();
	Entry.LastUsedSeconds = Entry.OpenedSeconds;
	// Current before the caps are applied, so the new trace is never the one freed, and the conversation's previous
	// trace, now held by nobody, is the first candidate. This pass frees memory before the load; trace_open runs
	// another once the trace is loaded, since only then does its memory count against the cap.
	Conversations.FindChecked(ConversationKey).CurrentSessionId = Id;
	EvictOverCaps(OutEvicted);
	return Id;
}

FInsightsTraceSession* FMcpServer::FindSession(const FString& Id) const
{
	const FTraceSessionEntry* Entry = Sessions.Find(Id);
	return Entry != nullptr ? Entry->Session.Get() : nullptr;
}

bool FMcpServer::FreeSession(const FString& Id, const FString& Reason)
{
	FTraceSessionEntry* Entry = Sessions.Find(Id);
	if (Entry == nullptr)
	{
		return false;
	}
	const bool bLoaded = Entry->Session.IsValid() && Entry->Session->IsLoaded();
	const FString File = bLoaded ? Entry->Session->GetLoadedFilePath() : FString();
	const FString Owner = Entry->OwnerConversationKey;
	Sessions.Remove(Id);
	for (TPair<FString, FConversation>& Conversation : Conversations)
	{
		if (Conversation.Value.CurrentSessionId.Equals(Id, ESearchCase::CaseSensitive))
		{
			Conversation.Value.CurrentSessionId.Empty();
		}
	}
	McpLog(FString::Printf(TEXT("Freed trace session %s (%s), opened by conversation '%s': %s"),
		*Id, File.IsEmpty() ? TEXT("no trace") : *File, *Owner, *Reason));
	return true;
}

bool FMcpServer::IsHeldAsCurrent(const FString& Id, bool bLiveOnly) const
{
	for (const TPair<FString, FConversation>& Conversation : Conversations)
	{
		if ((!bLiveOnly || Conversation.Value.NumClients > 0)
			&& Conversation.Value.CurrentSessionId.Equals(Id, ESearchCase::CaseSensitive))
		{
			return true;
		}
	}
	return false;
}

void FMcpServer::EvictOverCaps(TArray<FMcpEvictedSession>& OutEvicted)
{
	while (true)
	{
		const bool bOverCount = Limits.MaxSessions > 0 && Sessions.Num() > Limits.MaxSessions;
		const uint64 Resident = Limits.MaxMemoryBytes > 0 ? FPlatformMemory::GetStats().UsedPhysical : 0;
		const bool bOverMemory = Limits.MaxMemoryBytes > 0 && Resident > Limits.MaxMemoryBytes;
		if (!bOverCount && !bOverMemory)
		{
			break;
		}

		// The least recently used trace that no live conversation has as its current one.
		FString Victim;
		double OldestUse = TNumericLimits<double>::Max();
		for (const TPair<FString, FTraceSessionEntry>& Entry : Sessions)
		{
			if (Entry.Value.LastUsedSeconds < OldestUse && !IsHeldAsCurrent(Entry.Key, /*bLiveOnly*/ true))
			{
				Victim = Entry.Key;
				OldestUse = Entry.Value.LastUsedSeconds;
			}
		}
		if (Victim.IsEmpty())
		{
			McpLog(bOverCount
				? FString::Printf(TEXT("%d trace sessions loaded, over the cap of %d: each is the current trace of a live conversation"), Sessions.Num(), Limits.MaxSessions)
				: FString::Printf(TEXT("%llu MB resident, over the cap of %llu MB: each loaded trace is the current trace of a live conversation"),
					static_cast<unsigned long long>(Resident >> 20), static_cast<unsigned long long>(Limits.MaxMemoryBytes >> 20)));
			break;
		}

		FMcpEvictedSession Evicted;
		Evicted.Id = Victim;
		const FTraceSessionEntry& VictimEntry = Sessions.FindChecked(Victim);
		const bool bVictimLoaded = VictimEntry.Session.IsValid() && VictimEntry.Session->IsLoaded();
		Evicted.File = bVictimLoaded ? VictimEntry.Session->GetLoadedFilePath() : FString();
		FreeSession(Victim, bOverCount
			? FString::Printf(TEXT("evicted, %d trace sessions loaded, cap %d"), Sessions.Num(), Limits.MaxSessions)
			: FString::Printf(TEXT("evicted, %llu MB resident, cap %llu MB"),
				static_cast<unsigned long long>(Resident >> 20), static_cast<unsigned long long>(Limits.MaxMemoryBytes >> 20)));
		OutEvicted.Add(MoveTemp(Evicted));
		// So that the next memory check sees the freed pages: the allocator keeps them otherwise.
		FMemory::Trim(/*bTrimThreadCaches*/ true);
	}
}

void FMcpServer::ResolveCurrentSession(FMcpToolContext& Context)
{
	FConversation& Conversation = Conversations.FindChecked(Context.ConversationKey);
	if (!Conversation.CurrentSessionId.IsEmpty())
	{
		if (FInsightsTraceSession* Current = FindSession(Conversation.CurrentSessionId))
		{
			Context.Session = Current;
			Context.SessionId = Conversation.CurrentSessionId;
			return;
		}
		Conversation.CurrentSessionId.Empty();
	}

	// No current trace: the only loaded trace of the workspace serves (and HandleToolsCall makes it the current one once
	// a tool has worked on it); with several, the call has to name one.
	TArray<FString> Candidates;
	for (const TPair<FString, FTraceSessionEntry>& Entry : Sessions)
	{
		if (Entry.Value.Session.IsValid() && Entry.Value.Session->IsLoaded()
			&& IsOwnTrace(Entry.Value, Context.WorkspaceKey, Context.ConversationKey))
		{
			Candidates.Add(Entry.Key);
		}
	}
	if (Candidates.Num() == 1)
	{
		Context.Session = FindSession(Candidates[0]);
		Context.SessionId = Candidates[0];
	}
	else if (Candidates.Num() > 1)
	{
		Candidates.Sort([](const FString& A, const FString& B)
		{
			return FCString::Atoi(*A + 1) < FCString::Atoi(*B + 1);
		});
		TArray<FString> Described;
		for (const FString& Id : Candidates)
		{
			Described.Add(FString::Printf(TEXT("%s (%s)"), *Id, *Sessions.FindChecked(Id).Session->GetLoadedFilePath()));
		}
		Context.NoSessionHint = FString::Printf(TEXT("No current trace in this conversation; pass session_id. Loaded for this workspace: %s."), *FString::Join(Described, TEXT(", ")));
	}
}

bool FMcpServer::IsOwnTrace(
	const FTraceSessionEntry& Entry, const FString& WorkspaceKey, const FString& ConversationKey)
{
	// Without a workspace key a client shares its traces with nobody: only its own conversation's count.
	return WorkspaceKey.IsEmpty()
		? Entry.WorkspaceKey.IsEmpty() && Entry.OwnerConversationKey.Equals(ConversationKey, ESearchCase::CaseSensitive)
		: Entry.WorkspaceKey.Equals(WorkspaceKey, ESearchCase::CaseSensitive);
}

TArray<FMcpSessionListing> FMcpServer::ListSessions(const FMcpToolContext& Context, bool bAllWorkspaces) const
{
	const FConversation* Conversation = Conversations.Find(Context.ConversationKey);
	const FString CurrentId = Conversation != nullptr ? Conversation->CurrentSessionId : FString();
	const double NowSeconds = FPlatformTime::Seconds();

	TArray<FMcpSessionListing> Listings;
	for (const TPair<FString, FTraceSessionEntry>& Entry : Sessions)
	{
		if (!Entry.Value.Session.IsValid() || !Entry.Value.Session->IsLoaded())
		{
			continue;
		}
		if (!bAllWorkspaces && !IsOwnTrace(Entry.Value, Context.WorkspaceKey, Context.ConversationKey))
		{
			continue;
		}
		FMcpSessionListing Listing;
		Listing.Id = Entry.Key;
		Listing.Session = Entry.Value.Session.Get();
		Listing.WorkspaceKey = Entry.Value.WorkspaceKey;
		Listing.bCurrent = Entry.Key.Equals(CurrentId, ESearchCase::CaseSensitive);
		Listing.AgeSeconds = NowSeconds - Entry.Value.OpenedSeconds;
		Listings.Add(MoveTemp(Listing));
	}
	Listings.Sort([](const FMcpSessionListing& A, const FMcpSessionListing& B)
	{
		return FCString::Atoi(*A.Id + 1) < FCString::Atoi(*B.Id + 1);
	});
	return Listings;
}

int32 FMcpServer::CountLoadedSessions() const
{
	int32 Count = 0;
	for (const TPair<FString, FTraceSessionEntry>& Entry : Sessions)
	{
		if (Entry.Value.Session.IsValid() && Entry.Value.Session->IsLoaded())
		{
			++Count;
		}
	}
	return Count;
}

void FMcpServer::HandleMessage(FInputMessage& Message)
{
	CurrentClient = Message.Client;

	if (Message.Request.IsValid())
	{
		HandleRequest(Message.Request);
	}
	else
	{
		SendError(nullptr, -32700, TEXT("Parse error"));
	}

	CurrentClient.Reset();
}

void FMcpServer::SendResponse(const TSharedPtr<FJsonObject>& Response)
{
	// MCP: the receiver of notifications/cancelled should not respond to the cancelled request.
	if (UE::Tasks::FCancellationTokenScope::IsCurrentWorkCanceled())
	{
		LogToStderr(TEXT("Request cancelled; response not sent"));
		return;
	}

	if (!CurrentClient->Connection->WriteLine(SerializeMessage(Response.ToSharedRef())))
	{
		LogToStderr(TEXT("Response not sent: the client is gone"));
	}
}

void FMcpServer::SendError(const TSharedPtr<FJsonValue>& Id, int32 Code, const FString& Message)
{
	SendResponse(MakeErrorResponse(Id, Code, Message));
}

void FMcpServer::LogToStderr(const FString& Message)
{
	if (CurrentClient.IsValid())
	{
		McpLog(FString::Printf(TEXT("[%s] %s"), *CurrentClient->Info.Name, *Message));
	}
	else
	{
		McpLog(Message);
	}
}

/**
 * A non-finite double serializes as a bare inf, -inf or nan (on MSVC also -nan(ind)), which is not JSON: a strict
 * parser rejects the whole result. Replaces those tokens with null, outside strings only (valid JSON has no bare
 * words but true, false and null, so nothing else is touched), and returns the number of replacements; OutFixed is
 * set only when there were any.
 */
static int32 ReplaceNonFiniteNumbers(const FString& Json, FString& OutFixed)
{
	// Cheap exit for the usual case; the words inside strings (an "info" tool name) only cost the scan below.
	if (!Json.Contains(TEXT("inf"), ESearchCase::IgnoreCase) && !Json.Contains(TEXT("nan"), ESearchCase::IgnoreCase))
	{
		return 0;
	}
	FString Out;
	Out.Reserve(Json.Len());
	int32 Replaced = 0;
	bool bInString = false;
	for (int32 Index = 0; Index < Json.Len();)
	{
		const TCHAR Char = Json[Index];
		if (bInString)
		{
			Out.AppendChar(Char);
			if (Char == TEXT('\\') && Index + 1 < Json.Len())
			{
				Out.AppendChar(Json[Index + 1]);
				Index += 2;
				continue;
			}
			bInString = Char != TEXT('"');
			++Index;
			continue;
		}
		if (Char == TEXT('"'))
		{
			bInString = true;
			Out.AppendChar(Char);
			++Index;
			continue;
		}
		if (FChar::IsAlpha(Char))
		{
			int32 End = Index;
			while (End < Json.Len() && FChar::IsAlpha(Json[End]))
			{
				++End;
			}
			const FString Word = Json.Mid(Index, End - Index).ToLower();
			if (Word == TEXT("inf") || Word == TEXT("infinity") || Word == TEXT("nan"))
			{
				if (Out.Len() > 0 && Out[Out.Len() - 1] == TEXT('-'))
				{
					Out.LeftChopInline(1, EAllowShrinking::No);
				}
				if (Json.Mid(End, 5) == TEXT("(ind)"))
				{
					End += 5;
				}
				Out += TEXT("null");
				++Replaced;
			}
			else
			{
				Out += Json.Mid(Index, End - Index);
			}
			Index = End;
			continue;
		}
		Out.AppendChar(Char);
		++Index;
	}
	if (Replaced > 0)
	{
		OutFixed = MoveTemp(Out);
	}
	return Replaced;
}

void FMcpServer::SendToolResult(const TSharedPtr<FJsonValue>& Id, const FString& Text, bool bIsError)
{
	// Every tool result is JSON; one with a non-finite number is repaired here, and the log names it, so that the
	// tool gets fixed too (trace_asset_load_requests used to report inf for a request that never finished).
	FString Fixed;
	const bool bJson = Text.Len() > 0 && (Text[0] == TEXT('{') || Text[0] == TEXT('['));
	const int32 Replaced = bJson ? ReplaceNonFiniteNumbers(Text, Fixed) : 0;
	if (Replaced > 0)
	{
		McpLog(FString::Printf(TEXT("Tool result: replaced %d non-finite numbers with null"), Replaced));
	}
	const FString& SafeText = Replaced > 0 ? Fixed : Text;

	TSharedPtr<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
	Response->SetField(TEXT("id"), Id);

	TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();

	TSharedPtr<FJsonObject> ContentItem = MakeShared<FJsonObject>();
	ContentItem->SetStringField(TEXT("type"), TEXT("text"));
	ContentItem->SetStringField(TEXT("text"), SafeText);

	TArray<TSharedPtr<FJsonValue>> ContentArray;
	ContentArray.Add(MakeShared<FJsonValueObject>(ContentItem));
	Result->SetArrayField(TEXT("content"), ContentArray);

	if (bIsError)
	{
		Result->SetBoolField(TEXT("isError"), true);
	}

	Response->SetObjectField(TEXT("result"), Result);
	SendResponse(Response);
}

void FMcpServer::HandleRequest(const TSharedPtr<FJsonObject>& Request)
{
	FString Method;
	if (!Request->TryGetStringField(TEXT("method"), Method))
	{
		SendError(nullptr, -32600, TEXT("Invalid Request: missing method"));
		return;
	}

	TSharedPtr<FJsonValue> Id = Request->TryGetField(TEXT("id"));
	TSharedPtr<FJsonObject> Params;
	const TSharedPtr<FJsonObject>* ParamsObj = nullptr;
	if (Request->TryGetObjectField(TEXT("params"), ParamsObj))
	{
		Params = *ParamsObj;
	}

	if (!Id.IsValid() || Id->IsNull())
	{
		HandleNotification(Method);
		return;
	}

	if (Method == TEXT("initialize"))
	{
		HandleInitialize(Id, Params);
	}
	else if (Method == TEXT("tools/list"))
	{
		HandleToolsList(Id);
	}
	else if (Method == TEXT("tools/call"))
	{
		HandleToolsCall(Id, Params);
	}
	else if (Method == TEXT("ping"))
	{
		TSharedPtr<FJsonObject> Response = MakeShared<FJsonObject>();
		Response->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
		Response->SetField(TEXT("id"), Id);
		Response->SetObjectField(TEXT("result"), MakeShared<FJsonObject>());
		SendResponse(Response);
	}
	else
	{
		SendError(Id, -32601, FString::Printf(TEXT("Method not found: %s"), *Method));
	}
}

void FMcpServer::HandleNotification(const FString& Method)
{
	// notifications/initialized etc. -- acknowledge silently. The reader threads handle
	// notifications/cancelled (CancelRequest).
	LogToStderr(FString::Printf(TEXT("Notification: %s"), *Method));
}

void FMcpServer::HandleInitialize(const TSharedPtr<FJsonValue>& Id, const TSharedPtr<FJsonObject>& Params)
{
	TSharedPtr<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
	Response->SetField(TEXT("id"), Id);
	Response->SetObjectField(TEXT("result"), MakeInitializeResult());
	SendResponse(Response);
}

static const TCHAR* AccessModeToString(EMcpToolAccessMode AccessMode)
{
	switch (AccessMode)
	{
	case EMcpToolAccessMode::Write:
		return TEXT("write");
	case EMcpToolAccessMode::Execute:
		return TEXT("execute");
	case EMcpToolAccessMode::Read:
	default:
		return TEXT("read");
	}
}

// The registry is the single source of truth for all four fields.
static TSharedRef<FJsonObject> MakeToolListEntry(const IMcpTool& Tool)
{
	TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
	Entry->SetStringField(TEXT("name"), Tool.GetName().ToString());
	Entry->SetStringField(TEXT("description"), Tool.GetDescription());
	Entry->SetObjectField(TEXT("inputSchema"), Tool.GetInputJsonSchema());

	TSharedRef<FJsonObject> Annotations = MakeShared<FJsonObject>();
	Annotations->SetStringField(TEXT("accessMode"), AccessModeToString(Tool.GetAnnotations().AccessMode));
	Entry->SetObjectField(TEXT("annotations"), Annotations);

	return Entry;
}

// Build one tools/list entry for a meta-tool. Meta-tools are discovery/dispatch plumbing
// rather than trace operations, so they carry no accessMode annotation (annotations is an
// optional field under 2025-06-18); the entry is {name, description, inputSchema}.
static TSharedRef<FJsonObject> MakeMetaToolListEntry(const McpMetaTools::FMcpMetaToolInfo& Meta)
{
	TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
	Entry->SetStringField(TEXT("name"), Meta.Name.ToString());
	Entry->SetStringField(TEXT("description"), Meta.Description);
	Entry->SetObjectField(TEXT("inputSchema"), Meta.InputSchema);
	return Entry;
}

void FMcpServer::HandleToolsList(const TSharedPtr<FJsonValue>& Id)
{
	TArray<TSharedPtr<FJsonValue>> Tools;

	if (CurrentClient->Info.Visibility == EToolVisibility::ToolSearch)
	{
		const TArray<const IMcpTool*> TopLevelTools = Registry.GetTopLevelTools();
		const TArray<McpMetaTools::FMcpMetaToolInfo> MetaTools = McpMetaTools::GetMetaToolInfos();
		Tools.Reserve(TopLevelTools.Num() + MetaTools.Num());

		for (const IMcpTool* Tool : TopLevelTools)
		{
			Tools.Add(MakeShared<FJsonValueObject>(MakeToolListEntry(*Tool)));
		}
		for (const McpMetaTools::FMcpMetaToolInfo& Meta : MetaTools)
		{
			Tools.Add(MakeShared<FJsonValueObject>(MakeMetaToolListEntry(Meta)));
		}
	}
	else
	{
		// Eager (opt-in via UNREAL_INSIGHTS_MCP_EAGER_TOOLS): every registered tool is listed natively.
		Tools.Reserve(Registry.GetTools().Num());
		for (const TSharedRef<FMcpToolDefinition>& Tool : Registry.GetTools())
		{
			Tools.Add(MakeShared<FJsonValueObject>(MakeToolListEntry(*Tool)));
		}
	}

	TSharedPtr<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
	Response->SetField(TEXT("id"), Id);

	TSharedPtr<FJsonObject> Result = MakeShared<FJsonObject>();
	Result->SetArrayField(TEXT("tools"), Tools);
	Response->SetObjectField(TEXT("result"), Result);

	SendResponse(Response);
}

void FMcpServer::HandleToolsCall(const TSharedPtr<FJsonValue>& Id, const TSharedPtr<FJsonObject>& Params)
{
	// These fire before any tool lookup, so they are not a tool's concern.
	if (!Params.IsValid())
	{
		SendError(Id, -32602, TEXT("Invalid params: missing params object"));
		return;
	}

	FString ToolName;
	if (!Params->TryGetStringField(TEXT("name"), ToolName))
	{
		SendError(Id, -32602, TEXT("Invalid params: missing tool name"));
		return;
	}

	TSharedPtr<FJsonObject> Arguments;
	const TSharedPtr<FJsonObject>* ArgsObj = nullptr;
	if (Params->TryGetObjectField(TEXT("arguments"), ArgsObj))
	{
		Arguments = *ArgsObj;
	}
	if (!Arguments.IsValid())
	{
		Arguments = MakeShared<FJsonObject>();
	}

	// Build the per-call context first: the trace the call works on, plus closures into the session
	// registry. The registry's wrapper swaps Session for the one the call's session_id names; only
	// trace_open (directly or via call_tool) invokes OpenSession, and only trace_close CloseSession;
	// every query handler reads Session and treats null as "no trace loaded" (the shared net pre-guard
	// becomes each net handler's precondition). Context is stack-local, and the registry only changes
	// through these closures between and during messages on this thread, so capturing it by reference is safe.
	FMcpToolContext Context;
	Context.ServerMode = Mode;
	Context.WorkspaceKey = CurrentClient->Info.WorkspaceKey;
	Context.ConversationKey = CurrentClient->Info.ConversationKey;
	ResolveCurrentSession(Context);
	// The workspace's only trace, serving for want of a current one, becomes the conversation's current trace after the
	// call, once a tool has worked on it (see FMcpToolContext::bUsedSession); a call that only reports, names another
	// trace, reaches no tool or is rejected leaves the conversation without one.
	const FString OnlyTraceId =
		Conversations.FindChecked(Context.ConversationKey).CurrentSessionId.IsEmpty() ? Context.SessionId : FString();
	Context.OpenSession =
		[this, &Context](FString& OutId, TArray<FMcpEvictedSession>& OutEvicted) -> FInsightsTraceSession&
	{
		OutId = OpenSession(Context.WorkspaceKey, Context.ConversationKey, OutEvicted);
		Context.Session = FindSession(OutId);
		Context.SessionId = OutId;
		Context.NoSessionHint.Empty();
		// Loading the trace uses it: its grace starts when the load ends, not when it begins.
		Context.bUsedSession = true;
		return *Context.Session;
	};
	Context.ApplySessionCaps = [this](TArray<FMcpEvictedSession>& OutEvicted)
	{
		EvictOverCaps(OutEvicted);
	};
	Context.FindSession = [this](const FString& Id) -> FInsightsTraceSession*
	{
		return FindSession(Id);
	};
	Context.CloseSession = [this, &Context](const FString& Id) -> bool
	{
		const bool bFreed = FreeSession(Id, FString::Printf(TEXT("closed by conversation '%s'"), *Context.ConversationKey));
		if (bFreed && Context.SessionId.Equals(Id, ESearchCase::CaseSensitive))
		{
			Context.Session = nullptr;
			Context.SessionId.Empty();
		}
		return bFreed;
	};
	Context.ListSessions = [this, &Context](bool bAllWorkspaces) -> TArray<FMcpSessionListing>
	{
		return ListSessions(Context, bAllWorkspaces);
	};
	Context.NumLoadedSessions = CountLoadedSessions();

	// Resolve the handler, gated by the client's visibility mode so the dispatchable surface tracks
	// exactly what tools/list advertises (Epic's rule: a tool is callable only while registered,
	// and registration is mode-dependent -- ModelContextProtocolToolsetRegistryAdapter.cpp).
	const FName ToolKey(*ToolName);
	const bool bToolSearch = (CurrentClient->Info.Visibility == EToolVisibility::ToolSearch);
	FMcpToolResult Result;

	const bool bMetaTool =
		ToolKey == FName(McpMetaTools::ListToolsetsName)
		|| ToolKey == FName(McpMetaTools::DescribeToolsetName)
		|| ToolKey == FName(McpMetaTools::CallToolName);

	if (bMetaTool)
	{
		// Not registry entries, so route them by name.
		if (!bToolSearch)
		{
			SendError(Id, -32602, FString::Printf(TEXT("Unknown tool: %s"), *ToolName));
			return;
		}

		if (ToolKey == FName(McpMetaTools::ListToolsetsName))
		{
			Result = McpMetaTools::ListToolsets(Registry);
		}
		else if (ToolKey == FName(McpMetaTools::DescribeToolsetName))
		{
			Result = McpMetaTools::DescribeToolset(Registry, Arguments.ToSharedRef());
		}
		else
		{
			Result = McpMetaTools::CallTool(Registry, Context, Arguments.ToSharedRef());
		}
	}
	else
	{
		// FName comparison is case-insensitive, matching the old FString::operator== dispatch. In
		// tool-search mode only top-level tools are directly dispatchable; toolset tools are
		// reachable only through call_tool.
		const IMcpTool* Tool = Registry.FindByName(ToolKey);
		const bool bReachable = (Tool != nullptr) && (!bToolSearch || Tool->GetToolset().IsNone());
		if (!bReachable)
		{
			SendError(Id, -32602, FString::Printf(TEXT("Unknown tool: %s"), *ToolName));
			return;
		}
		Result = Tool->Run(Context, Arguments.ToSharedRef());
	}

	// The traces the call worked on, named or current, and any other it reported (the range B trace of a compare),
	// count as used: the grace of an unheld trace starts over. A call that only reported, reached no tool or was
	// rejected used none, and pins nothing.
	if (Context.bUsedSession)
	{
		const double UsedSeconds = FPlatformTime::Seconds();
		auto MarkUsed = [this, UsedSeconds](const FString& Id)
		{
			if (FTraceSessionEntry* Used = Id.IsEmpty() ? nullptr : Sessions.Find(Id))
			{
				Used->LastUsedSeconds = UsedSeconds;
			}
		};
		MarkUsed(Context.SessionId);
		for (const FString& OtherId : Context.OtherSessionIds)
		{
			MarkUsed(OtherId);
		}
		if (!OnlyTraceId.IsEmpty() && Context.SessionId.Equals(OnlyTraceId, ESearchCase::CaseSensitive) && Sessions.Contains(OnlyTraceId))
		{
			Conversations.FindChecked(Context.ConversationKey).CurrentSessionId = OnlyTraceId;
		}
	}

	if (Result.bProtocolError)
	{
		SendError(Id, Result.ErrorCode, Result.Text);
	}
	else
	{
		SendToolResult(Id, Result.Text, Result.bToolError);
	}
}

bool ReadStdinLine(FString& OutLine)
{
	std::string StdLine;
	if (!std::getline(std::cin, StdLine))
	{
		return false;
	}
	OutLine = UTF8_TO_TCHAR(StdLine.c_str());
	return true;
}

static FCriticalSection& GetStdoutLock()
{
	static FCriticalSection StdoutLock;
	return StdoutLock;
}

bool WriteStdoutLine(const FString& Line)
{
	const FTCHARToUTF8 Utf8(*Line);
	return WriteStdoutUtf8Line(Utf8.Get(), Utf8.Length());
}

bool WriteStdoutUtf8Line(const ANSICHAR* Utf8, int32 Length)
{
	FScopeLock Lock(&GetStdoutLock());
	const bool bWritten = fwrite(Utf8, 1, Length, stdout) == static_cast<size_t>(Length) && fputc('\n', stdout) != EOF;
	return fflush(stdout) == 0 && bWritten;
}

void RunStdioServer()
{
	FMcpServer Server(EMcpServerMode::SingleProcess, /*ConversationGraceSeconds*/ -1.0, ReadSessionLimitsFromEnv());

	FMcpClientInfo Info;
	Info.Name = TEXT("stdio");
	// The one client's traces are its workspace's; the key only labels them, as the proxy's hello does for the daemon.
	Info.WorkspaceKey = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREAL_INSIGHTS_MCP_WORKSPACE")).TrimStartAndEnd();
	if (Info.WorkspaceKey.IsEmpty())
	{
		Info.WorkspaceKey = FPlatformMisc::GetEnvironmentVariable(TEXT("CLAUDE_PROJECT_DIR")).TrimStartAndEnd();
	}
	Info.Visibility = ResolveToolVisibilityFromEnv();
	const TSharedRef<FMcpClient> Client = Server.AddClient(MakeShared<FStdioConnection>(), Info);

	McpLog(FString::Printf(TEXT("UnrealInsightsMCP server started; trace session caps: %s"), *Server.GetSessionLimits().Describe()));

	FThread ReaderThread(TEXT("McpStdinReader"), [&Server, Client]()
	{
		FString Line;
		while (ReadStdinLine(Line))
		{
			Server.ReceiveLine(Client, Line);
		}
		Server.CloseClientInput(Client);
	});

	while (Server.GetNumClients() > 0)
	{
		Server.Pump(IdlePumpIntervalMs);
	}

	ReaderThread.Join();

	McpLog(TEXT("UnrealInsightsMCP server shutting down"));
}
