// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HttpConnection.h"
#include "HttpConnectionContext.h"
#include "HttpConnectionRequestReadContext.h"
#include "HttpConnectionResponseWriteContext.h"
#include "HttpRouter.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "HttpRequestHandlerIterator.h"
#include "HttpServerConstants.h"
#include "HttpServerConstantsPrivate.h"

#include "Sockets.h"
#include "SocketSubsystem.h"
#include "Stats/Stats.h"
#include "Containers/Array.h"

DEFINE_LOG_CATEGORY(LogHttpConnection)

FHttpConnection::FHttpConnection(FSocket* InSocket, TSharedPtr<FHttpRouter> InRouter, uint32 InOriginPort, uint32 InConnectionId)
	: Socket(InSocket)
	,Router(InRouter)
	,OriginPort(InOriginPort)
	,ConnectionId(InConnectionId)
	,ReadContext(InSocket)
	,WriteContext(InSocket)
	,ConnectionLiveness(MakeShared<FHttpConnectionLiveness>())
{
	check(nullptr != Socket);

	Config = FHttpServerConfig::GetConnectionConfig();
}

FHttpConnection::~FHttpConnection()
{
	check(nullptr == Socket);
}

void FHttpConnection::Tick(float DeltaTime)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_FHttpConnection_Tick);
	const float AwaitReadTimeout = bKeepAlive ?
		ConnectionKeepAliveTimeout : ConnectionTimeout;

	// Each state makes progress before it checks its timeout, because the idle clocks only advance inside that progress, so a check made first acts one tick late and closes a connection that became ready during that extra tick, with a reset when request bytes were already buffered.
	switch (State)
	{
	case EHttpConnectionState::AwaitingRead:
		BeginRead(DeltaTime);
		if (State == EHttpConnectionState::AwaitingRead && (ReadContext.GetElapsedIdleTime() > AwaitReadTimeout || ReadContext.GetSecondsWaitingForReadableSocket() > AwaitReadTimeout))
		{
			Destroy(EConnectionDestroyReason::AwaitReadTimeout);
		}
		break;

	case EHttpConnectionState::Reading:
		ContinueRead(DeltaTime);
		if (State == EHttpConnectionState::Reading && ReadContext.GetElapsedIdleTime() > ConnectionTimeout)
		{
			Destroy(EConnectionDestroyReason::ReadTimeout);
		}
		break;

	case EHttpConnectionState::AwaitingProcessing:
		// The route opt-in limits the extra peeking read to handlers that accept losing half-closed responses.
		if (bDetectClientDisconnect && HasPeerClosed())
		{
			Destroy(EConnectionDestroyReason::ClientDisconnect);
		}
		break;

	case EHttpConnectionState::Writing:
		ContinueWrite(DeltaTime);
		if (State == EHttpConnectionState::Writing && WriteContext.GetElapsedIdleTime() > ConnectionTimeout)
		{
			Destroy(EConnectionDestroyReason::WriteTimeout);
		}
		break;

	case EHttpConnectionState::Destroyed:
		ensure(false);
		break;
	}
}

void FHttpConnection::ChangeState(EHttpConnectionState NewState)
{
	check(EHttpConnectionState::Destroyed != State);
	check(NewState != State);

	UE_LOGF(LogHttpConnection, Verbose,
				 "ChangingState: %d => %d", int(State), int(NewState));
	State = NewState;
}

void FHttpConnection::TransferState(EHttpConnectionState CurrentState, EHttpConnectionState NextState)
{
	check(CurrentState == State);
	check(NextState != CurrentState);
	ChangeState(NextState);
}

void FHttpConnection::BeginRead(float DeltaTime)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_FHttpConnection_BeginRead);
	const FTimespan WaitTime = FTimespan::FromMilliseconds(Config.BeginReadWaitTimeMS);
	if (!Socket->Wait(ESocketWaitConditions::WaitForRead, WaitTime))
	{
		const float SecondsPollingSocketThisFrame = WaitTime.GetTotalSeconds();
		// We don't add DeltaTime on the first attempt as only 1ms has passed since we started waiting for the socket to be reachable.
		const float SecondsPollingSocketSinceLastFrame = ReadContext.GetSecondsWaitingForReadableSocket() == 0.f ? SecondsPollingSocketThisFrame : DeltaTime + SecondsPollingSocketThisFrame;
		ReadContext.AddSecondsWaitingForReadableSocket(SecondsPollingSocketSinceLastFrame);
	}
	else
	{
		UE_LOGF(LogHttpConnection, Verbose,
			"SecondsWaitingForReadableSocket\t [%d][%u]-%u : %f",
				OriginPort, ConnectionId, LastRequestNumber, ReadContext.GetSecondsWaitingForReadableSocket());

		ReadContext.ResetSecondsWaitingForReadableSocket();

		// The socket is reachable, however there may not be data in the pipe
		uint32 PendingDataSize = 0;
		if (Socket->HasPendingData(PendingDataSize))
		{
			TransferState(EHttpConnectionState::AwaitingRead, EHttpConnectionState::Reading);
			LastRequestNumber++;
			ReadContext.ResetContext();
			ContinueRead(DeltaTime);
		}
		else if (HasPeerClosed())
		{
			// Readable without data is the client's end-of-file. Keeping the connection until the keep-alive timeout
			// would hold the client's socket half-closed that long, which exhausts clients that open many connections.
			Destroy(EConnectionDestroyReason::ClientClosed);
		}
		else
		{
			ReadContext.AddElapsedIdleTime(DeltaTime);
		}
	}
}

void FHttpConnection::ContinueRead(float DeltaTime)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_FHttpConnection_ContinueRead);
	check(State == EHttpConnectionState::Reading);

	auto ReaderState = ReadContext.ReadStream(DeltaTime);

	switch (ReaderState)
	{
	case EHttpConnectionContextState::Continue:
		break;

	case EHttpConnectionContextState::Done:
		CompleteRead(ReadContext.GetRequest());
		break;

	case EHttpConnectionContextState::Error:
		HandleReadError(ReadContext.GetErrorCode(), *ReadContext.GetErrorStr());
		break;
	}
}

void FHttpConnection::CompleteRead(const TSharedPtr<FHttpServerRequest>& Request)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_FHttpConnection_CompleteRead);
	const TArray<FString>* ConnectionHeaders = Request->Headers.Find(UE_HTTP_SERVER_HEADER_KEYS_CONNECTION);
	const TArray<FString> EmptyConnectionHeaders;
	bKeepAlive = ResolveKeepAlive(Request->HttpVersion, ConnectionHeaders ? *ConnectionHeaders : EmptyConnectionHeaders);
	bIsHeadRequest = (Request->Verb == EHttpServerRequestVerbs::VERB_HEAD);

	// Handlers must copy the token because ReadContext.ResetContext releases the request on the next read, while the connection can survive across requests.
	// Set even once `Destroy` reset the token, so the request still reads as connection-backed rather than synthesised.
	Request->ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(ConnectionLiveness);

	TWeakPtr<FHttpConnection> WeakThisPtr(AsShared());
	FHttpResultCallback OnProcessingComplete =
		[WeakThisPtr,
		OriginPortCapture = OriginPort,
		ConnectionIdCapture = ConnectionId,
		LastRequestNumberCapture = LastRequestNumber,
		ResponseVersionCapture = Request->HttpVersion,
		bIsHeadRequest = (Request->Verb == EHttpServerRequestVerbs::VERB_HEAD)]
	(TUniquePtr<FHttpServerResponse>&& Response)
	{
		TSharedPtr<FHttpConnection> SharedThisPtr = WeakThisPtr.Pin();
		if (SharedThisPtr.IsValid())
		{
			UE_LOGF(LogHttpConnection, Verbose,
				"EndProcessRequest\t [%d][%u]-%u : %u",
						 OriginPortCapture, ConnectionIdCapture, LastRequestNumberCapture, int(Response->Code));

			// A streaming handler using `MultipleWriteStream | HasAdditionalWrites` may invoke this callback again after the connection has already been torn down by `HandleWriteError` mid-stream. The `WeakThisPtr` still pins during the window before `FHttpListener::RemoveDestroyedConnections` runs, so the only way to detect the disconnect here is the connection state. Drop the response silently.
			if (EHttpConnectionState::Destroyed == SharedThisPtr->GetState())
			{
				UE_LOGF(LogHttpConnection, Verbose,
					"EndProcessRequest dropped (connection destroyed)\t [%d][%u]-%u : %u",
							 OriginPortCapture, ConnectionIdCapture, LastRequestNumberCapture, int(Response->Code));
				return;
			}

			if (LastRequestNumberCapture != SharedThisPtr->LastRequestNumber || !SharedThisPtr->ExpectsAnotherResponse())
			{
				UE_LOGF(LogHttpConnection, Verbose, "EndProcessRequest dropped (request no longer expects a response)\t [%d][%u]-%u : %u", OriginPortCapture, ConnectionIdCapture, LastRequestNumberCapture, int(Response->Code));
				return;
			}

			// A continuation without an open stream from this request would send raw bytes without a status line, and headers inside an open stream would corrupt its framing.
			const bool bIsContinuation = EnumHasAnyFlags(Response->Flags, EHttpServerResponseFlags::SkipHeaderWrite);
			const bool bStreamOpen = SharedThisPtr->IsStreamOpen();
			if (bIsContinuation && !bStreamOpen)
			{
				UE_LOGF(LogHttpConnection, Verbose, "EndProcessRequest dropped (no open stream to continue)\t [%d][%u]-%u : %u", OriginPortCapture, ConnectionIdCapture, LastRequestNumberCapture, int(Response->Code));
				return;
			}
			if (!bIsContinuation && bStreamOpen)
			{
				UE_LOGF(LogHttpConnection, Warning, "EndProcessRequest closing connection (headers inside an open stream)\t [%d][%u]-%u : %u", OriginPortCapture, ConnectionIdCapture, LastRequestNumberCapture, int(Response->Code));
				SharedThisPtr->Destroy(EConnectionDestroyReason::WriteError);
				return;
			}

			// A continuation never sends its status line, so only a response that writes headers can be an informational response.
			const uint16 ResponseCode = static_cast<uint16>(Response->Code);
			if (ResponseVersionCapture != HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1 && ResponseCode >= 100 && ResponseCode < 200 && !bIsContinuation)
			{
				UE_LOGF(LogHttpConnection, Verbose, "EndProcessRequest dropped (informational responses need HTTP/1.1)\t [%d][%u]-%u : %u", OriginPortCapture, ConnectionIdCapture, LastRequestNumberCapture, int(Response->Code));
				return;
			}

			// Normalise headers up-front so the response is ready to write whether we dispatch now or queue.
			Response->HttpVersion = ResponseVersionCapture;

			// The callback contract does not bound cross-tick invocations, so every response accepted while a write is still draining keeps its order until `CompleteWrite` reaches it.
			if (EHttpConnectionState::Writing == SharedThisPtr->GetState())
			{
				if (!bIsContinuation)
				{
					SharedThisPtr->PendingInheritedFramingBodyless = FHttpConnectionResponseWriteContext::IsBodyless(*Response, bIsHeadRequest);
				}
				SharedThisPtr->PendingResponses.PushLast(MoveTemp(Response));
				UE_LOGF(LogHttpConnection, Verbose,
					"EndProcessRequest queued (mid-Writing)\t [%d][%u]-%u : %d pending",
					OriginPortCapture, ConnectionIdCapture, LastRequestNumberCapture, SharedThisPtr->PendingResponses.Num());
				return;
			}

			// Ensure this result callback was called at least once
			check(EHttpConnectionState::AwaitingProcessing == SharedThisPtr->GetState());

			SharedThisPtr->BeginWrite(MoveTemp(Response), LastRequestNumberCapture);
		}
	};

	ProcessRequest(Request, OnProcessingComplete);
}

void FHttpConnection::ProcessRequest(const TSharedPtr<FHttpServerRequest>& Request, const FHttpResultCallback& OnProcessingComplete)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_FHttpConnection_ProcessRequest);
	TransferState(EHttpConnectionState::Reading, EHttpConnectionState::AwaitingProcessing);

	UE_LOGF(LogHttpConnection, Verbose,
		"BeginProcessRequest\t [%d][%u]-%u : %ls", 
		OriginPort, ConnectionId, LastRequestNumber, *Request->RelativePath.GetPath());

	bool bRequestHandled = false;
	bDetectClientDisconnect = false;
	auto RequestHandlerIterator = Router->CreateRequestHandlerIterator(Request);
	while (const FHttpRequestHandler* RequestHandlerPtr = RequestHandlerIterator.Next())
	{
		if (!RequestHandlerPtr->IsBound())
		{
			UE_LOGF(LogHttpConnection, Verbose, "Skipping an unbound FHttpRequestHandler.");
			continue;
		}

		// Resolved before `Execute`, which may park the request and reach `Tick` before this loop unwinds.
		bDetectClientDisconnect = RequestHandlerIterator.GetMatchedRouteOptions().bDetectClientDisconnect;

		bRequestHandled = RequestHandlerPtr->Execute(*Request, OnProcessingComplete);
		if (bRequestHandled)
		{
			break;
		}

		// A nested tick can destroy us inside `Execute` now that `AwaitingProcessing` is ticked, and nothing is owed to a peer that already left.
		if (State == EHttpConnectionState::Destroyed)
		{
			return;
		}

		bDetectClientDisconnect = false;
		// If this handler didn't accept, ensure they did not invoke the result callback
		check(State == EHttpConnectionState::AwaitingProcessing);
	}

	if (!bRequestHandled)
	{
		auto Response = FHttpServerResponse::Error(EHttpServerResponseCodes::NotFound, UE_HTTP_SERVER_ERROR_STR_ROUTE_HANDLER_NOT_FOUND);
		OnProcessingComplete(MoveTemp(Response));
	}
}

void FHttpConnection::BeginWrite(TUniquePtr<FHttpServerResponse>&& Response, uint32 RequestNumber)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_FHttpConnection_BeginWrite);
	// Ensure the passed-in request number is the one we expect
	check(RequestNumber == LastRequestNumber);

	ChangeState(EHttpConnectionState::Writing);

	if (FHttpConnectionResponseWriteContext::IsBodyStreamCombinedWithOtherBody(*Response))
	{
		// The response may open or continue a stream that later callbacks write to. Only closing the
		// connection keeps them from writing into a message that cannot be framed.
		UE_LOGF(LogHttpConnection, Warning,
			"BodyStream combined with Body=%d bytes, Flags=0x%x, StreamingBodyQueue=%d; closing without a response	 [%d][%u]-%u",
			Response->Body.Num(), static_cast<uint32>(Response->Flags), Response->StreamingBodyQueue.IsValid() ? 1 : 0,
			OriginPort, ConnectionId, LastRequestNumber);
		HandleWriteError(UE_HTTP_SERVER_ERROR_STR_BODY_STREAM_COMBINED_WITH_BODY);
		return;
	}
	if (Response->BodyStream.IsValid() && !FHttpConnectionResponseWriteContext::IsReadableBodyStream(*Response->BodyStream))
	{
		UE_LOGF(LogHttpConnection, Error, "%ls (%ls); sending a 500	 [%d][%u]-%u",
			UE_HTTP_SERVER_ERROR_STR_INVALID_BODY_STREAM, *FHttpConnectionResponseWriteContext::DescribeBodyStream(*Response->BodyStream),
			OriginPort, ConnectionId, LastRequestNumber);
		// The replacement is a final response, so callbacks queued after the original informational response cannot follow it.
		PendingResponses.Empty();
		PendingInheritedFramingBodyless.Reset();
		const HttpVersion::EHttpServerHttpVersion ResponseHttpVersion = Response->HttpVersion;
		Response = FHttpServerResponse::Error(EHttpServerResponseCodes::ServerError, UE_HTTP_SERVER_ERROR_STR_INVALID_BODY_STREAM);
		Response->HttpVersion = ResponseHttpVersion;
	}

	// Couple framing to connection lifecycle: a close-delimited response (streaming on a peer below
	// HTTP/1.1, under RFC 9112 section 6.1) requires the connection to close at end-of-stream so the client
	// sees an EOF that delineates end-of-message. Override `bKeepAlive` here, before the `Keep-Alive`
	// header would otherwise be added below, and emit the matching `Connection: close` response header
	// so the wire promise and the server-side state machine agree.
	if (FHttpConnectionResponseWriteContext::ResponseForcesConnectionClose(*Response, bIsHeadRequest))
	{
		bKeepAlive = false;
		Response->Headers.Add(UE_HTTP_SERVER_HEADER_KEYS_CONNECTION, { TEXT("close") });
	}

	if (bKeepAlive)
	{
		FString KeepAliveTimeoutStr = FString::Printf(TEXT("timeout=%f"), ConnectionKeepAliveTimeout);
		TArray<FString> KeepAliveTimeoutValue = { MoveTemp(KeepAliveTimeoutStr) };
		Response->Headers.Add(UE_HTTP_SERVER_HEADER_KEYS_KEEP_ALIVE, MoveTemp(KeepAliveTimeoutValue));
	}

	// The listener's writing pass writes a BodyStream response, so a request dispatched earlier in the
	// same tick does not get a second budget of archive reads from this call.
	const bool bWaitForWritingPass = Response->BodyStream.IsValid() && !bIsHeadRequest;
	WriteContext.ResetContext(MoveTemp(Response), bIsHeadRequest);
	if (!bWaitForWritingPass)
	{
		ContinueWrite(0.0f);
	}
}

void FHttpConnection::ContinueWrite(float DeltaTime)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_FHttpConnection_ContinueWrite);
	check(State == EHttpConnectionState::Writing);

	auto WriterState = WriteContext.WriteStream(DeltaTime);
	switch (WriterState)
	{
	case EHttpConnectionContextState::Continue:
		break;

	case EHttpConnectionContextState::Done:
		CompleteWrite();
		break;

	case EHttpConnectionContextState::Error:
		HandleWriteError(*WriteContext.GetErrorStr());
		break;
	}
}

void FHttpConnection::CompleteWrite()
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_FHttpConnection_CompleteWrite);
	check(EHttpConnectionState::Writing == State);

	// `CloseAfterWrite` overrides keep-alive and further writes: the just-written response explicitly requested
	// that the connection be torn down. Used by streaming responses (`MultipleWriteStream`) without
	// `Content-Length` or chunked framing - the socket close is the client's only end-of-message signal. Any
	// queued `PendingResponses` are dropped along with the connection, as for a graceful destroy.
	if (bGracefulDestroyRequested || WriteContext.ShouldCloseAfterWrite())
	{
		Destroy(EConnectionDestroyReason::WriteComplete);
		return;
	}

	// Drain a response queued by `OnProcessingComplete` while we were mid-`Writing`. Transition
	// through `AwaitingProcessing` so `BeginWrite` can re-enter `Writing` cleanly. `LastRequestNumber`
	// is reused as-is: the queued response was produced for the same request as the
	// in-flight one, and `LastRequestNumber` only advances on a new read - which cannot happen
	// while state is `Writing`.
	if (!PendingResponses.IsEmpty())
	{
		// A queued response can finish inside `BeginWrite`, so only the outermost call starts queued responses, in a loop, to keep the stack depth constant for any backlog.
		bPendingResponseReady = true;
		if (bDrainingPendingResponses)
		{
			return;
		}
		TGuardValue<bool> DrainGuard(bDrainingPendingResponses, true);
		while (bPendingResponseReady && State == EHttpConnectionState::Writing && !PendingResponses.IsEmpty())
		{
			bPendingResponseReady = false;
			TUniquePtr<FHttpServerResponse> NextResponse = MoveTemp(PendingResponses.First());
			PendingResponses.PopFirst();
			if (PendingResponses.IsEmpty())
			{
				// Releasing the backing storage keeps a drained backlog from holding its peak allocation for the rest of a keep-alive connection.
				PendingResponses.Empty();
				PendingInheritedFramingBodyless.Reset();
			}
			UE_LOGF(LogHttpConnection, Verbose,
				"EndProcessRequest drained (queued mid-Writing)\t [%d][%u]-%u : %d pending",
				OriginPort, ConnectionId, LastRequestNumber, PendingResponses.Num());
			ChangeState(EHttpConnectionState::AwaitingProcessing);
			BeginWrite(MoveTemp(NextResponse), LastRequestNumber);
		}
		return;
	}

	// `HasAdditionalWrites` wins over `bKeepAlive`, because a close-delimited stream opener clears `bKeepAlive` while its continuations still flow, and an informational response still waits for its final response.
	if (WriteContext.HasAdditionalWrites())
	{
		ChangeState(EHttpConnectionState::AwaitingProcessing);
	}
	else if (bKeepAlive)
	{
		ChangeState(EHttpConnectionState::AwaitingRead);
	}
	else
	{
		Destroy(EConnectionDestroyReason::WriteComplete);
	}
}

bool FHttpConnection::ExpectsAnotherResponse() const
{
	if (State == EHttpConnectionState::AwaitingProcessing)
	{
		return true;
	}
	if (State != EHttpConnectionState::Writing)
	{
		return false;
	}
	return LastAcceptedResponseHasAdditionalWrites();
}

bool FHttpConnection::LastAcceptedResponseHasAdditionalWrites() const
{
	return PendingResponses.IsEmpty() ? WriteContext.HasAdditionalWrites() : FHttpConnectionResponseWriteContext::HasAdditionalWrites(*PendingResponses.Last(), bIsHeadRequest);
}

bool FHttpConnection::IsStreamOpen() const
{
	// The previous request's last response never expects more writes, so its framing cannot open a stream for the current request.
	const bool bLastResponseExpectsMore = LastAcceptedResponseHasAdditionalWrites();
	return bLastResponseExpectsMore && !IsInheritedFramingBodyless();
}

bool FHttpConnection::IsInheritedFramingBodyless() const
{
	return PendingInheritedFramingBodyless.IsSet() ? PendingInheritedFramingBodyless.GetValue() : WriteContext.IsBodyless();
}

void FHttpConnection::RequestDestroy(bool bGraceful)
{
	if (EHttpConnectionState::Destroyed == State)
	{
		return;
	}

	bGracefulDestroyRequested = bGraceful;

	// If we aren't gracefully destroying, or we are otherwise already 
	// awaiting a read operation (not started yet), destroy() immediately.
	if (!bGracefulDestroyRequested || State == EHttpConnectionState::AwaitingRead)
	{
		Destroy(EConnectionDestroyReason::DestroyRequest);
	}
}

void FHttpConnection::Destroy(EConnectionDestroyReason Reason)
{
	check(State != EHttpConnectionState::Destroyed);
	ChangeState(EHttpConnectionState::Destroyed);

	// Unconditional: a socketless connection carries a response no better than one still holding a socket.
	ConnectionLiveness.Reset();

	if (!PendingResponses.IsEmpty())
	{
		UE_LOGF(LogHttpConnection, Verbose, "EndProcessRequest dropped (%ls)\t [%d][%u]-%u : %d pending", LexToString(Reason), OriginPort, ConnectionId, LastRequestNumber, PendingResponses.Num());
		PendingResponses.Empty();
		PendingInheritedFramingBodyless.Reset();
	}

	if (Socket)
	{
		ISocketSubsystem *SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		if (SocketSubsystem)
		{
			SocketSubsystem->DestroySocket(Socket);
		}
		// `ReadContext` and `WriteContext` keep their own copies of this pointer, so every entry into them stays state-gated behind `Destroyed`.
		Socket = nullptr;

		if (Reason == EConnectionDestroyReason::ClientDisconnect)
		{
			// Handler authors need to identify disconnects that abandon an outstanding response.
			UE_LOGF(LogHttpConnection, Log, "ConnectionDestroyed, Reason: %ls", LexToString(Reason));
		}
		else
		{
			UE_LOGF(LogHttpConnection, Verbose, "ConnectionDestroyed, Reason: %ls", LexToString(Reason));
		}
	}
}

void FHttpConnection::HandleReadError(EHttpServerResponseCodes ErrorCode, const TCHAR* ErrorCodeStr)
{
	UE_LOGF(LogHttpConnection, Error, "%ls", ErrorCodeStr);

	// Forcibly Reply
	bKeepAlive = false;
	bIsHeadRequest = false;
	TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Error(ErrorCode, ErrorCodeStr);
	TSharedPtr<FHttpServerRequest> Request = ReadContext.GetRequest();
	if (Request.IsValid())
	{
		Response->HttpVersion = Request->HttpVersion;
	}
	else
	{
		UE_LOGF(LogHttpConnection, Verbose, "Http Request is null, unable to parse version.");
		Response->HttpVersion = HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_UNKNOWN;
	}

	BeginWrite(MoveTemp(Response), LastRequestNumber);
}

void FHttpConnection::HandleWriteError(const TCHAR* ErrorCodeStr)
{
	UE_LOGF(LogHttpConnection, Error, "%ls	 [%d][%u]-%u", ErrorCodeStr, OriginPort, ConnectionId, LastRequestNumber);

	// Forcibly Close
	bKeepAlive = false;
	Destroy(EConnectionDestroyReason::WriteError);
}

bool FHttpConnection::HasPeerClosed() const
{
	// A write-side-only shutdown is indistinguishable from a close here and costs an opted-in awaiting peer its response.
	// A peer that pipelines and then closes reads as still present until its bytes are consumed, which a parked request does not do.
	// Sound only here, where nothing drains the read side, so end-of-file is the peer's and not ours.
	check(State == EHttpConnectionState::AwaitingProcessing || State == EHttpConnectionState::AwaitingRead);

	if (Socket == nullptr)
	{
		return false;
	}

	// One peek, because a pending-data test paired with a readable test lets a byte arriving between them read as end-of-file and tear down a live connection.
	// Idle answers `SE_EWOULDBLOCK`, so this relies on the non-blocking socket `FHttpListener::AcceptConnections` sets.
	// A peer that sends neither FIN nor RST can look idle indefinitely, so this probe cannot guarantee reachability.
	uint8 PeekedByte = 0;
	int32 PeekedBytesRead = 0;
	return !Socket->Recv(&PeekedByte, 1, PeekedBytesRead, ESocketReceiveFlags::Peek);
}

namespace HttpConnectionUtils
{
	static bool ContainsConnectionOption(const TArray<FString>& ConnectionHeaders, const TCHAR* ConnectionOption)
	{
		for (const FString& FieldLineValue : ConnectionHeaders)
		{
			const TArray<FString> Members = HttpRequestHeaderUtils::ParseCommaSeparatedMembers(FieldLineValue);
			for (const FString& Member : Members)
			{
				if (Member.Equals(ConnectionOption, ESearchCase::IgnoreCase))
				{
					return true;
				}
			}
		}

		return false;
	}
}

bool FHttpConnection::ResolveKeepAlive(HttpVersion::EHttpServerHttpVersion HttpVersion, const TArray<FString>& ConnectionHeaders)
{
	if (HttpConnectionUtils::ContainsConnectionOption(ConnectionHeaders, TEXT("close")))
	{
		return false;
	}

	return HttpVersion == HttpVersion::EHttpServerHttpVersion::HTTP_VERSION_1_1 || HttpConnectionUtils::ContainsConnectionOption(ConnectionHeaders, TEXT("keep-alive"));
}
