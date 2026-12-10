// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#if WITH_TESTS

#include "ModelContextProtocolSession.h"

#include "HttpResultCallback.h"
#include "HttpServerResponse.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

class FJsonObject;
class FModelContextProtocolServer;
struct FHttpConnectionLiveness;
struct FHttpServerRequest;
struct IModelContextProtocolTool;

namespace UE::ModelContextProtocol
{
	// One captured write on a tool call's connection, recorded so assertions can run after the call returns.
	struct FCapturedResponse
	{
		EHttpServerResponseFlags Flags = EHttpServerResponseFlags::None;
		FString ContentType;
		FString Body;

		// Set when the write opened a body-queue stream; later frames land in the queue rather than in further writes.
		TSharedPtr<TQueue<TArray<uint8>, EQueueMode::Spsc>> StreamingBodyQueue;
		TSharedPtr<TAtomic<bool>> StreamingBodyComplete;
	};

	// Outcome of the reissued-request-id race; FirstConnectionWrites must be 1, the cancellation terminator alone.
	struct FReissuedRequestIdRaceResult
	{
		int32 FirstConnectionWrites = 0;
		bool bReissueDuringDrainRejected = false;
		bool bReissueAfterDrainAccepted = false;
	};

	// Outcome of a stale completion landing after its id was reissued untracked, where only InvocationSerial separates the two invocations.
	struct FUntrackedReissueStaleCompletionResult
	{
		bool bReissueAccepted = false;
		int32 ReissuedWritesAfterStaleCompletion = 0;
		int32 ReissuedWritesAfterOwnCompletion = 0;
	};

	// Test-only accessor for `FModelContextProtocolServer` privates. Friended by the production class.
	// Implementations live in the production module so they can touch private state without DLL exports
	// leaking onto the production class itself.
	class FServerAccessor
	{
	public:
		static MODELCONTEXTPROTOCOL_API bool ProcessPostRequest(FModelContextProtocolServer& Server, const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete);
		static MODELCONTEXTPROTOCOL_API bool ProcessJsonRpcCall(FModelContextProtocolServer& Server, const FHttpServerRequest& Request, const TSharedPtr<FJsonValue>& RequestId, const FString& Method, const TSharedPtr<FJsonObject>& Params, TOptional<EProtocolVersion> Version, const FHttpResultCallback& OnComplete);
		static MODELCONTEXTPROTOCOL_API bool ProcessGetRequest(FModelContextProtocolServer& Server, const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete);
		static MODELCONTEXTPROTOCOL_API bool ProcessDeleteRequest(FModelContextProtocolServer& Server, const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete);
		static MODELCONTEXTPROTOCOL_API bool ProcessOptionsRequest(FModelContextProtocolServer& Server, const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete);
		static MODELCONTEXTPROTOCOL_API TUniquePtr<FHttpServerResponse> CreateResultResponse(const TSharedPtr<FJsonValue>& RequestId, const TSharedPtr<FJsonValue>& Result, EProtocolVersion Version, const FString& Method, const FString* SessionId = nullptr);
		static MODELCONTEXTPROTOCOL_API TUniquePtr<FHttpServerResponse> CreateErrorResponse(const TSharedPtr<FJsonValue>& RequestId, int32 ErrorCode, const FString& ErrorMessage);
		static MODELCONTEXTPROTOCOL_API TSharedRef<FModelContextProtocolSession> AddInitializedSession(FModelContextProtocolServer& Server, const FString& SessionId, EProtocolVersion Version = EProtocolVersion::Version2025_11_25);
		static MODELCONTEXTPROTOCOL_API bool RunToolCall(FModelContextProtocolServer& Server, const TSharedPtr<FModelContextProtocolSession>& Session, const TSharedPtr<FJsonValue>& RequestId, const FString& ToolName, const FHttpServerRequest& Request, const TSharedPtr<FJsonObject>& Arguments = nullptr, const FHttpResultCallback& OnComplete = FHttpResultCallback(), bool bWithProgressToken = false);
		static MODELCONTEXTPROTOCOL_API int32 GetUnfinishedToolInvocationCount();
		static MODELCONTEXTPROTOCOL_API void SetTaskClock(FModelContextProtocolServer& Server, TFunction<FDateTime()> Clock);
		static MODELCONTEXTPROTOCOL_API uint64 GetTaskReservedResultBytes(const FModelContextProtocolServer& Server);
		static MODELCONTEXTPROTOCOL_API int32 GetTaskRecordCount(const FModelContextProtocolServer& Server);
		static MODELCONTEXTPROTOCOL_API int32 GetUnfinishedTaskCount(const FModelContextProtocolServer& Server);
		static MODELCONTEXTPROTOCOL_API void GetTaskFallbackCounts(const FModelContextProtocolServer& Server, uint64& ExecutionFallbacks, uint64& RecordFallbacks, uint64& PayloadFallbacks);
		static MODELCONTEXTPROTOCOL_API uint64 GetTaskStoredResultBytes(const FModelContextProtocolServer& Server);
		static MODELCONTEXTPROTOCOL_API int32 GetTaskPayloadObserverCount(const FModelContextProtocolServer& Server, const FString& TaskId);
		static MODELCONTEXTPROTOCOL_API void ScheduleTaskChanged(FModelContextProtocolServer& Server, const FString& TaskId);
		static MODELCONTEXTPROTOCOL_API void ScheduleResourceChanged(FModelContextProtocolServer& Server, const FString& Uri);
		static MODELCONTEXTPROTOCOL_API int32 CountChangeNotificationBindings(const FModelContextProtocolServer& Server);
		static MODELCONTEXTPROTOCOL_API void MakeSubscriptionHeartbeatsDue(FModelContextProtocolServer& Server);
		static MODELCONTEXTPROTOCOL_API void GetSubscriptionCounts(const FModelContextProtocolServer& Server, int32& ActiveStreams, int32& PendingIdentifiers, int32& QueuedChunks);
		static MODELCONTEXTPROTOCOL_API int32 GetSessionCount(const FModelContextProtocolServer& Server);
		static MODELCONTEXTPROTOCOL_API int32 GetSessionlessActiveRequestCount(const FModelContextProtocolServer& Server);

		// The accessor never removes the session, so Server teardown drives StreamWrite: declare the Server after anything that callback captures.
		static MODELCONTEXTPROTOCOL_API void AddInitializedSessionWithEventStream(FModelContextProtocolServer& Server, const FHttpResultCallback& StreamWrite);

		// No RunAsync runs, so a tool relying on a stored completion has nothing to drive; cancellation writes through EventStreamWrite when set, otherwise OnComplete, and either may fire during teardown.
		// Pass ConnectionLiveness to make the request sweepable: releasing the caller's strong reference stands in for the client disconnecting. Left null, the context looks synthesised and the sweep skips it.
		static MODELCONTEXTPROTOCOL_API FModelContextProtocolToolRequestId AddInitializedSessionWithTool(FModelContextProtocolServer& Server, const FString& SessionId, const TSharedPtr<IModelContextProtocolTool>& Tool, const FHttpResultCallback& OnComplete = FHttpResultCallback(), const FHttpResultCallback& EventStreamWrite = FHttpResultCallback(), const TSharedPtr<FHttpConnectionLiveness>& ConnectionLiveness = nullptr);

		// The DELETE handler's own HTTP response is discarded; per-request cancellation writes still reach the stored callbacks.
		static MODELCONTEXTPROTOCOL_API void ProcessDeleteRequestForSession(FModelContextProtocolServer& Server, const FString& SessionId);

		// Drive Server.Stop(); exposed only to keep the privates-touching test surface on one entry point.
		static MODELCONTEXTPROTOCOL_API void StopServer(FModelContextProtocolServer& Server);

		// Drive the server's per-frame tick once.
		static MODELCONTEXTPROTOCOL_API void Tick(FModelContextProtocolServer& Server, float DeltaTime);

		// Peek whether a `tools/list_changed` broadcast is currently scheduled but not yet drained.
		static MODELCONTEXTPROTOCOL_API bool IsBroadcastScheduled(const FModelContextProtocolServer& Server);

		// Peek whether Start registered a ticker. A server that refused its port must not be ticking.
		static MODELCONTEXTPROTOCOL_API bool IsTicking(const FModelContextProtocolServer& Server);

		// Peek whether the given session id is still in Server.Sessions. Reports membership only.
		static MODELCONTEXTPROTOCOL_API bool HasSession(const FModelContextProtocolServer& Server, const FString& SessionId);

		// Drive a valid `initialize` request; the handler answers synchronously, so the single write has landed on return.
		static MODELCONTEXTPROTOCOL_API FCapturedResponse RunInitializeAndCaptureResponse(FModelContextProtocolServer& Server);

		// Captures every response in order; the tool runs synchronously, so all writes have landed on return.
		static MODELCONTEXTPROTOCOL_API TArray<FCapturedResponse> RunToolCallAndCaptureResponses(
			FModelContextProtocolServer& Server,
			const TSharedRef<IModelContextProtocolTool>& Tool,
			bool bWithProgressToken,
			bool bAcceptsEventStream = false);

		// Dequeues the frames a body-queue stream has received so far, as text, including the opening comment.
		static MODELCONTEXTPROTOCOL_API TArray<FString> DrainStreamingBody(const TSharedPtr<TQueue<TArray<uint8>, EQueueMode::Spsc>>& StreamingBodyQueue);

		// Without bAcceptsEventStream the call is unary even with a progress token and yields only the cancellation write; with it and a token, the single write opens a body-queue stream that receives the cancellation. Use a mock with bCompleteOnCancel to exercise the no-double-write bail.
		static MODELCONTEXTPROTOCOL_API TArray<FCapturedResponse> RunDeferredToolCallThenCancel(
			FModelContextProtocolServer& Server,
			const TSharedRef<IModelContextProtocolTool>& Tool,
			bool bWithProgressToken,
			bool bCancelViaDelete = false,
			bool bAcceptsEventStream = false);

		// The id is reissued while draining (rejected) and again after CompleteInvocation(0) drains it (accepted, then driven by CompleteInvocation(1)); the tool must start with no deferred invocations, defer in RunAsync order, and not complete-on-cancel.
		static MODELCONTEXTPROTOCOL_API FReissuedRequestIdRaceResult RunReissuedRequestIdRace(
			FModelContextProtocolServer& Server,
			const TSharedRef<IModelContextProtocolTool>& Tool,
			const TFunctionRef<void(int32 InvocationIndex)>& CompleteInvocation);

		// Empties the drain set after the cancel to stand in for the past-cap state, so the reissue is accepted; CompleteInvocation(0)'s stale result must not reach the reissued connection, which only CompleteInvocation(1) may answer. Tool preconditions match RunReissuedRequestIdRace.
		static MODELCONTEXTPROTOCOL_API FUntrackedReissueStaleCompletionResult RunUntrackedReissueStaleCompletion(
			FModelContextProtocolServer& Server,
			const TSharedRef<IModelContextProtocolTool>& Tool,
			const TFunctionRef<void(int32 InvocationIndex)>& CompleteInvocation);
	};
}

#endif // WITH_TESTS
