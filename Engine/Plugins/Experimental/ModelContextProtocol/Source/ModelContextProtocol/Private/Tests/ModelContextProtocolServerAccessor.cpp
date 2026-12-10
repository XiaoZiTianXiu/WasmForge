// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolServerAccessor.h"

#if WITH_TESTS

#include "IModelContextProtocolModule.h"
#include "IModelContextProtocolTool.h"
#include "ModelContextProtocol.h"
#include "ModelContextProtocolServer.h"
#include "ModelContextProtocolSession.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HttpServerRequest.h"
#include "Templates/SharedPointer.h"

// A bodyless terminator has an empty Body whose GetData() is null, so only convert when there are bytes to read.
namespace UE::ModelContextProtocol::Tests
{
	FCapturedResponse CaptureResponse(const TUniquePtr<FHttpServerResponse>& Response)
	{
		FCapturedResponse Entry;
		if (Response.IsValid())
		{
			Entry.Flags = Response->Flags;
			if (const TArray<FString>* ContentTypeValues = Response->Headers.Find(TEXT("content-type")))
			{
				if (!ContentTypeValues->IsEmpty())
				{
					Entry.ContentType = (*ContentTypeValues)[0];
				}
			}
			if (Response->Body.Num() > 0)
			{
				Entry.Body = FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response->Body.GetData()), Response->Body.Num()));
			}
			Entry.StreamingBodyQueue = Response->StreamingBodyQueue;
			Entry.StreamingBodyComplete = Response->StreamingBodyComplete;
		}
		return Entry;
	}
}

namespace UE::ModelContextProtocol
{
	bool FServerAccessor::ProcessPostRequest(FModelContextProtocolServer& Server, const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
	{
		return Server.ProcessPostRequest(Request, OnComplete);
	}

	bool FServerAccessor::ProcessJsonRpcCall(FModelContextProtocolServer& Server, const FHttpServerRequest& Request, const TSharedPtr<FJsonValue>& RequestId, const FString& Method, const TSharedPtr<FJsonObject>& Params, TOptional<EProtocolVersion> Version, const FHttpResultCallback& OnComplete)
	{
		return Server.ProcessJsonRpcCall(Request, RequestId, Method, Params, Version, OnComplete);
	}

	bool FServerAccessor::ProcessGetRequest(FModelContextProtocolServer& Server, const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
	{
		return Server.ProcessGetRequest(Request, OnComplete);
	}

	bool FServerAccessor::ProcessDeleteRequest(FModelContextProtocolServer& Server, const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
	{
		return Server.ProcessDeleteRequest(Request, OnComplete);
	}

	bool FServerAccessor::ProcessOptionsRequest(FModelContextProtocolServer& Server, const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
	{
		return Server.ProcessOptionsRequest(Request, OnComplete);
	}

	TSharedRef<FModelContextProtocolSession> FServerAccessor::AddInitializedSession(FModelContextProtocolServer& Server, const FString& SessionId, EProtocolVersion Version)
	{
		const TSharedRef<FModelContextProtocolSession> Session = MakeShared<FModelContextProtocolSession>(Version);
		Session->ID = SessionId;
		Session->Status = EModelContextProtocolSessionStatus::Initialized;
		Server.Sessions.Add(Session);
		return Session;
	}

	int32 FServerAccessor::GetSessionCount(const FModelContextProtocolServer& Server)
	{
		return Server.Sessions.Num();
	}

	int32 FServerAccessor::GetSessionlessActiveRequestCount(const FModelContextProtocolServer& Server)
	{
		return Server.RequestState.ActiveRequests.Num();
	}

	bool FServerAccessor::RunToolCall(FModelContextProtocolServer& Server, const TSharedPtr<FModelContextProtocolSession>& Session, const TSharedPtr<FJsonValue>& RequestId, const FString& ToolName, const FHttpServerRequest& Request, const TSharedPtr<FJsonObject>& Arguments, const FHttpResultCallback& OnComplete, bool bWithProgressToken)
	{
		const TSharedRef<FJsonObject> Parameters = MakeShared<FJsonObject>();
		Parameters->SetStringField(TEXT("name"), ToolName);
		Parameters->SetObjectField(TEXT("arguments"), Arguments.IsValid() ? Arguments.ToSharedRef() : MakeShared<FJsonObject>());
		if (bWithProgressToken)
		{
			const TSharedRef<FJsonObject> Metadata = MakeShared<FJsonObject>();
			Metadata->SetNumberField(TEXT("progressToken"), 1);
			Parameters->SetObjectField(TEXT("_meta"), Metadata);
		}
		const FHttpResultCallback Complete = OnComplete.IsSet() ? OnComplete : FHttpResultCallback([](TUniquePtr<FHttpServerResponse>&&) {});
		// A caller that asks for progress is a streaming client, which, as real clients do, accepts an event stream.
		FHttpServerRequest StreamingRequest = Request;
		if (bWithProgressToken && !StreamingRequest.Headers.Contains(TEXT("Accept")))
		{
			StreamingRequest.Headers.Add(TEXT("Accept"), { TEXT("application/json, text/event-stream") });
		}
		// Streaming also needs heartbeats on, so a streaming test does not depend on the interval setting.
		TGuardValue<float> ProgressInterval(ProgressIntervalSeconds, bWithProgressToken && ProgressIntervalSeconds <= 0.0f ? 1.0f : ProgressIntervalSeconds);
		if (!Session.IsValid())
		{
			return Server.ProcessJsonRpcCall(StreamingRequest, RequestId, TEXT("tools/call"), Parameters, EProtocolVersion::Version2026_07_28, Complete);
		}
		FHttpServerRequest SessionRequest = StreamingRequest;
		SessionRequest.Headers.Add(TEXT("Mcp-Session-Id"), {Session->ID});
		return Server.ProcessJsonRpcCall(SessionRequest, RequestId, TEXT("tools/call"), Parameters, TOptional<EProtocolVersion>(), Complete);
	}

	void FServerAccessor::AddInitializedSessionWithEventStream(FModelContextProtocolServer& Server, const FHttpResultCallback& StreamWrite)
	{
		TSharedPtr<FModelContextProtocolSession> Session = MakeShared<FModelContextProtocolSession>(EProtocolVersion::Version2025_11_25);
		Session->Status = EModelContextProtocolSessionStatus::Initialized;
		FModelContextProtocolToolRequestId RequestId(MakeShared<FJsonValueString>(TEXT("test")));
		FModelContextProtocolToolContext& Context = Session->RequestState.ActiveRequests.Add(RequestId);
		Context.EventStreamWrite = StreamWrite;
		Context.InvocationSerial = ++Session->RequestState.NextInvocationSerial;
		Server.Sessions.Add(Session);
	}

	FModelContextProtocolToolRequestId FServerAccessor::AddInitializedSessionWithTool(FModelContextProtocolServer& Server, const FString& SessionId, const TSharedPtr<IModelContextProtocolTool>& Tool, const FHttpResultCallback& OnComplete, const FHttpResultCallback& EventStreamWrite, const TSharedPtr<FHttpConnectionLiveness>& ConnectionLiveness)
	{
		TSharedPtr<FModelContextProtocolSession> Session = MakeShared<FModelContextProtocolSession>(EProtocolVersion::Version2025_11_25);
		Session->ID = SessionId;
		Session->Status = EModelContextProtocolSessionStatus::Initialized;

		FModelContextProtocolToolRequestId RequestId(MakeShared<FJsonValueString>(FString::Printf(TEXT("test-request-%s"), *SessionId)));
		FModelContextProtocolToolContext& Context = Session->RequestState.ActiveRequests.Add(RequestId);
		Context.Tool = Tool;
		Context.OnComplete = OnComplete;
		Context.EventStreamWrite = EventStreamWrite;
		Context.InvocationSerial = ++Session->RequestState.NextInvocationSerial;
		if (ConnectionLiveness.IsValid())
		{
			Context.ConnectionLiveness = TWeakPtr<const FHttpConnectionLiveness>(ConnectionLiveness);
		}

		Server.Sessions.Add(Session);
		return FModelContextProtocolToolRequestId(RequestId.GetRequestId(), Session->ID, Context.InvocationSerial);
	}

	void FServerAccessor::ProcessDeleteRequestForSession(FModelContextProtocolServer& Server, const FString& SessionId)
	{
		FHttpServerRequest Request;
		Request.Headers.Add(TEXT("Mcp-Session-Id"), { SessionId });

		// A no-op callback discards the handler's own framing; the tests only care about session-list mutation and tool cancellation.
		FHttpResultCallback NoOp = [](TUniquePtr<FHttpServerResponse>&&) {};

		Server.ProcessDeleteRequest(Request, NoOp);
	}

	void FServerAccessor::StopServer(FModelContextProtocolServer& Server)
	{
		Server.Stop();
	}

	bool FServerAccessor::HasSession(const FModelContextProtocolServer& Server, const FString& SessionId)
	{
		return Server.Sessions.ContainsByPredicate([&SessionId](const TSharedPtr<FModelContextProtocolSession>& InSession)
			{
				return InSession.IsValid() && (InSession->ID == SessionId);
			});
	}

	FCapturedResponse FServerAccessor::RunInitializeAndCaptureResponse(FModelContextProtocolServer& Server)
	{
		// Heap-own the capture buffer, as the sibling helpers do, so it stays valid if the handler ever keeps the callback past return.
		const TSharedRef<FCapturedResponse> Captured = MakeShared<FCapturedResponse>();
		FHttpResultCallback Capture = [Captured](TUniquePtr<FHttpServerResponse>&& Response)
		{
			*Captured = Tests::CaptureResponse(Response);
		};

		const TSharedPtr<FJsonValue> RequestId = MakeShared<FJsonValueString>(TEXT("test-initialize"));
		TSharedRef<FJsonObject> Params = MakeShared<FJsonObject>();
		Params->SetStringField(TEXT("protocolVersion"), ProtocolVersion);
		Params->SetObjectField(TEXT("capabilities"), MakeShared<FJsonObject>());
		TSharedRef<FJsonObject> ClientInfo = MakeShared<FJsonObject>();
		ClientInfo->SetStringField(TEXT("name"), TEXT("server-accessor-test"));
		ClientInfo->SetStringField(TEXT("version"), TEXT("1"));
		Params->SetObjectField(TEXT("clientInfo"), ClientInfo);
		const FHttpServerRequest Request;
		Server.ProcessInitializeJsonRpcCall(Request, RequestId, Params, Capture);

		return *Captured;
	}

	TArray<FCapturedResponse> FServerAccessor::RunToolCallAndCaptureResponses(
		FModelContextProtocolServer& Server,
		const TSharedRef<IModelContextProtocolTool>& Tool,
		bool bWithProgressToken,
		bool bAcceptsEventStream)
	{
		// The handler resolves the tool through IModelContextProtocolModule::FindTool, so it must be registered for the call.
		TSharedPtr<FModelContextProtocolSession> Session = MakeShared<FModelContextProtocolSession>(EProtocolVersion::Version2025_11_25);
		Session->ID = TEXT("accessor-toolcall-session");
		Session->Status = EModelContextProtocolSessionStatus::Initialized;
		Server.Sessions.Add(Session);

		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		Module.AddTool(Tool);

		// Build tools/call params: { "name": <tool>, "arguments": {}, ["_meta": { "progressToken": 1 }] }
		TSharedPtr<FJsonObject> Params = MakeShared<FJsonObject>();
		Params->SetStringField(TEXT("name"), Tool->GetName());
		Params->SetObjectField(TEXT("arguments"), MakeShared<FJsonObject>());
		if (bWithProgressToken)
		{
			TSharedPtr<FJsonObject> Meta = MakeShared<FJsonObject>();
			Meta->SetField(TEXT("progressToken"), MakeShared<FJsonValueNumber>(1));
			Params->SetObjectField(TEXT("_meta"), Meta);
		}

		// Heap-own the capture buffer: the callback is copied into Context.OnComplete unconditionally, so a stack local would dangle if a tool kept it past return.
		const TSharedRef<TArray<FCapturedResponse>> Captured = MakeShared<TArray<FCapturedResponse>>();
		FHttpResultCallback Capture = [Captured](TUniquePtr<FHttpServerResponse>&& Response)
		{
			Captured->Add(Tests::CaptureResponse(Response));
		};

		const TSharedPtr<FJsonValue> RequestId = MakeShared<FJsonValueString>(TEXT("test-call"));
		FHttpServerRequest Request;
		if (bAcceptsEventStream)
		{
			Request.Headers.Add(TEXT("Accept"), { TEXT("application/json, text/event-stream") });
		}
		// Streaming also needs heartbeats on, so a streaming test does not depend on the interval setting.
		TGuardValue<float> ProgressInterval(ProgressIntervalSeconds, bWithProgressToken && bAcceptsEventStream && ProgressIntervalSeconds <= 0.0f ? 1.0f : ProgressIntervalSeconds);
		Server.ProcessToolCallJsonRpcCall(Request, RequestId, Params, Session, Session->NegotiatedProtocolVersion, Capture);

		Module.RemoveTool(Tool);
		Server.Sessions.Remove(Session);

		return *Captured;
	}

	TArray<FString> FServerAccessor::DrainStreamingBody(const TSharedPtr<TQueue<TArray<uint8>, EQueueMode::Spsc>>& StreamingBodyQueue)
	{
		TArray<FString> Frames;
		if (StreamingBodyQueue.IsValid())
		{
			TArray<uint8> Chunk;
			while (StreamingBodyQueue->Dequeue(Chunk))
			{
				Frames.Add(FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Chunk.GetData()), Chunk.Num())));
			}
		}
		return Frames;
	}

	TArray<FCapturedResponse> FServerAccessor::RunDeferredToolCallThenCancel(
		FModelContextProtocolServer& Server,
		const TSharedRef<IModelContextProtocolTool>& Tool,
		bool bWithProgressToken,
		bool bCancelViaDelete,
		bool bAcceptsEventStream)
	{
		const FString SessionIdString = TEXT("accessor-deferred-session");

		TSharedPtr<FModelContextProtocolSession> Session = MakeShared<FModelContextProtocolSession>(EProtocolVersion::Version2025_11_25);
		Session->ID = SessionIdString;
		Session->Status = EModelContextProtocolSessionStatus::Initialized;
		Server.Sessions.Add(Session);

		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		Module.AddTool(Tool);

		// Heap-own the capture buffer: the tool may keep the callback parked past return if a slot is left undriven.
		const TSharedRef<TArray<FCapturedResponse>> Captured = MakeShared<TArray<FCapturedResponse>>();
		FHttpResultCallback Capture = [Captured](TUniquePtr<FHttpServerResponse>&& Response)
		{
			Captured->Add(Tests::CaptureResponse(Response));
		};

		const TSharedPtr<FJsonValue> ToolCallRequestId = MakeShared<FJsonValueString>(TEXT("test-call"));

		TSharedPtr<FJsonObject> ToolCallParams = MakeShared<FJsonObject>();
		ToolCallParams->SetStringField(TEXT("name"), Tool->GetName());
		ToolCallParams->SetObjectField(TEXT("arguments"), MakeShared<FJsonObject>());
		if (bWithProgressToken)
		{
			TSharedPtr<FJsonObject> Meta = MakeShared<FJsonObject>();
			Meta->SetField(TEXT("progressToken"), MakeShared<FJsonValueNumber>(1));
			ToolCallParams->SetObjectField(TEXT("_meta"), Meta);
		}

		FHttpServerRequest Request;
		if (bAcceptsEventStream)
		{
			Request.Headers.Add(TEXT("Accept"), { TEXT("application/json, text/event-stream") });
		}
		// Streaming also needs heartbeats on, so a streaming test does not depend on the interval setting.
		TGuardValue<float> ProgressInterval(ProgressIntervalSeconds, bWithProgressToken && bAcceptsEventStream && ProgressIntervalSeconds <= 0.0f ? 1.0f : ProgressIntervalSeconds);
		Server.ProcessToolCallJsonRpcCall(Request, ToolCallRequestId, ToolCallParams, Session, Session->NegotiatedProtocolVersion, Capture);

		// Both paths reach CancelActiveRequest through live production code, so a synchronous completion routes back through the real HandleToolResult continuation.
		if (bCancelViaDelete)
		{
			// Server-initiated teardown: writes the cancellation error terminator (bWriteCancelledResponse=true).
			FHttpServerRequest DeleteRequest;
			DeleteRequest.Headers.Add(TEXT("Mcp-Session-Id"), { SessionIdString });
			FHttpResultCallback NoOp = [](TUniquePtr<FHttpServerResponse>&&) {};
			Server.ProcessDeleteRequest(DeleteRequest, NoOp);
		}
		else
		{
			// Client-initiated notifications/cancelled: suppresses the JSON-RPC response for the cancelled id.
			TSharedPtr<FJsonObject> CancelParams = MakeShared<FJsonObject>();
			CancelParams->SetField(TEXT("requestId"), ToolCallRequestId);
			FHttpResultCallback NoOp = [](TUniquePtr<FHttpServerResponse>&&) {};
			Server.ProcessNotificationCancelledJsonRpcCall(Request, /*RequestId*/nullptr, CancelParams, Session.ToSharedRef(), NoOp);
		}

		Module.RemoveTool(Tool);
		Server.Sessions.Remove(Session);

		return *Captured;
	}

	FReissuedRequestIdRaceResult FServerAccessor::RunReissuedRequestIdRace(
		FModelContextProtocolServer& Server,
		const TSharedRef<IModelContextProtocolTool>& Tool,
		const TFunctionRef<void(int32 InvocationIndex)>& CompleteInvocation)
	{
		const FString SessionIdString = TEXT("reissue-race-session");

		TSharedPtr<FModelContextProtocolSession> Session = MakeShared<FModelContextProtocolSession>(EProtocolVersion::Version2025_11_25);
		Session->ID = SessionIdString;
		Session->Status = EModelContextProtocolSessionStatus::Initialized;
		Server.Sessions.Add(Session);

		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		Module.AddTool(Tool);

		const TSharedPtr<FJsonValue> ReusedRequestId = MakeShared<FJsonValueString>(TEXT("reused-id"));

		auto MakeParams = [&Tool]()
		{
			TSharedPtr<FJsonObject> Params = MakeShared<FJsonObject>();
			Params->SetStringField(TEXT("name"), Tool->GetName());
			Params->SetObjectField(TEXT("arguments"), MakeShared<FJsonObject>());
			return Params;
		};

		const FHttpServerRequest Request;

		// Heap-own the counters: the tool may park a callback past return.
		const TSharedRef<FReissuedRequestIdRaceResult> Out = MakeShared<FReissuedRequestIdRaceResult>();

		// Invocation 1: parked in-flight (deferred). FirstConnectionWrites counts writes to its connection.
		FHttpResultCallback FirstCapture = [Out](TUniquePtr<FHttpServerResponse>&&) { ++Out->FirstConnectionWrites; };
		Server.ProcessToolCallJsonRpcCall(Request, ReusedRequestId, MakeParams(), Session, Session->NegotiatedProtocolVersion, FirstCapture);

		// The tool has not completed, so this leaves the id pending-completion.
		TSharedPtr<FJsonObject> CancelParams = MakeShared<FJsonObject>();
		CancelParams->SetField(TEXT("requestId"), ReusedRequestId);
		FHttpResultCallback NoOp = [](TUniquePtr<FHttpServerResponse>&&) {};
		Server.ProcessNotificationCancelledJsonRpcCall(Request, /*RequestId*/nullptr, CancelParams, Session.ToSharedRef(), NoOp);

		// Reissued while the first invocation is still draining: must be rejected, so the two never coexist.
		const TSharedRef<bool> DuringDrainWroteError = MakeShared<bool>(false);
		FHttpResultCallback DuringDrainCapture = [DuringDrainWroteError](TUniquePtr<FHttpServerResponse>&& Response)
		{
			if (Response.IsValid() && Response->Body.Num() > 0)
			{
				const FString Body(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response->Body.GetData()), Response->Body.Num()));
				// Accumulate, never overwrite: a second write on this connection is itself the regression being watched for.
				*DuringDrainWroteError |= Body.Contains(TEXT("\"error\""));
			}
		};
		Server.ProcessToolCallJsonRpcCall(Request, ReusedRequestId, MakeParams(), Session, Session->NegotiatedProtocolVersion, DuringDrainCapture);
		Out->bReissueDuringDrainRejected = *DuringDrainWroteError && !Session->RequestState.ActiveRequests.Contains(FModelContextProtocolToolRequestId(ReusedRequestId));

		// The late completion is discarded and drains the marker, freeing the id.
		CompleteInvocation(0);

		// Reissue after the drain: now accepted (a new active entry is created and no error is written).
		const TSharedRef<bool> AfterDrainWroteError = MakeShared<bool>(false);
		FHttpResultCallback AfterDrainCapture = [AfterDrainWroteError](TUniquePtr<FHttpServerResponse>&& Response)
		{
			if (Response.IsValid() && Response->Body.Num() > 0)
			{
				const FString Body(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(Response->Body.GetData()), Response->Body.Num()));
				*AfterDrainWroteError |= Body.Contains(TEXT("\"error\""));
			}
		};
		Server.ProcessToolCallJsonRpcCall(Request, ReusedRequestId, MakeParams(), Session, Session->NegotiatedProtocolVersion, AfterDrainCapture);
		Out->bReissueAfterDrainAccepted = !*AfterDrainWroteError && Session->RequestState.ActiveRequests.Contains(FModelContextProtocolToolRequestId(ReusedRequestId));

		// Drain the accepted reissue's own completion so no callback outlives this call.
		CompleteInvocation(1);

		Module.RemoveTool(Tool);
		Server.Sessions.Remove(Session);

		return *Out;
	}

	FUntrackedReissueStaleCompletionResult FServerAccessor::RunUntrackedReissueStaleCompletion(
		FModelContextProtocolServer& Server,
		const TSharedRef<IModelContextProtocolTool>& Tool,
		const TFunctionRef<void(int32 InvocationIndex)>& CompleteInvocation)
	{
		const FString SessionIdString = TEXT("untracked-reissue-session");

		TSharedPtr<FModelContextProtocolSession> Session = MakeShared<FModelContextProtocolSession>(EProtocolVersion::Version2025_11_25);
		Session->ID = SessionIdString;
		Session->Status = EModelContextProtocolSessionStatus::Initialized;
		Server.Sessions.Add(Session);

		IModelContextProtocolModule& Module = IModelContextProtocolModule::GetChecked();
		Module.AddTool(Tool);

		const TSharedPtr<FJsonValue> ReusedRequestId = MakeShared<FJsonValueString>(TEXT("reused-id"));

		auto MakeParams = [&Tool]()
		{
			TSharedPtr<FJsonObject> Params = MakeShared<FJsonObject>();
			Params->SetStringField(TEXT("name"), Tool->GetName());
			Params->SetObjectField(TEXT("arguments"), MakeShared<FJsonObject>());
			return Params;
		};

		const FHttpServerRequest Request;

		// Heap-own the counter: the tool may park a callback past return.
		const TSharedRef<int32> ReissuedWrites = MakeShared<int32>(0);
		FUntrackedReissueStaleCompletionResult Out;

		// Invocation 1: parked in-flight, then cancelled by the client. Its connection is not under test here.
		FHttpResultCallback FirstCapture = [](TUniquePtr<FHttpServerResponse>&&) {};
		Server.ProcessToolCallJsonRpcCall(Request, ReusedRequestId, MakeParams(), Session, Session->NegotiatedProtocolVersion, FirstCapture);

		TSharedPtr<FJsonObject> CancelParams = MakeShared<FJsonObject>();
		CancelParams->SetField(TEXT("requestId"), ReusedRequestId);
		FHttpResultCallback NoOp = [](TUniquePtr<FHttpServerResponse>&&) {};
		Server.ProcessNotificationCancelledJsonRpcCall(Request, /*RequestId*/nullptr, CancelParams, Session.ToSharedRef(), NoOp);

		// Stand in for the cap having been reached: past it CancelActiveRequest records nothing, so the reissue below is admitted.
		Session->RequestState.CancelledRequestsPendingCompletion.Empty();

		FHttpResultCallback ReissueCapture = [ReissuedWrites](TUniquePtr<FHttpServerResponse>&&) { ++(*ReissuedWrites); };
		Server.ProcessToolCallJsonRpcCall(Request, ReusedRequestId, MakeParams(), Session, Session->NegotiatedProtocolVersion, ReissueCapture);
		Out.bReissueAccepted = Session->RequestState.ActiveRequests.Contains(FModelContextProtocolToolRequestId(ReusedRequestId));

		// The serial mismatch must discard this late result rather than write it to the reissued call, which now owns the only entry under this id.
		CompleteInvocation(0);
		Out.ReissuedWritesAfterStaleCompletion = *ReissuedWrites;

		CompleteInvocation(1);
		Out.ReissuedWritesAfterOwnCompletion = *ReissuedWrites;

		Module.RemoveTool(Tool);
		Server.Sessions.Remove(Session);

		return Out;
	}

	void FServerAccessor::Tick(FModelContextProtocolServer& Server, float DeltaTime)
	{
		Server.Tick(DeltaTime);
	}

	bool FServerAccessor::IsBroadcastScheduled(const FModelContextProtocolServer& Server)
	{
		return Server.bToolsListChangedBroadcastScheduled;
	}

	bool FServerAccessor::IsTicking(const FModelContextProtocolServer& Server)
	{
		return Server.TickerHandle.IsValid();
	}
}

#endif // WITH_TESTS
