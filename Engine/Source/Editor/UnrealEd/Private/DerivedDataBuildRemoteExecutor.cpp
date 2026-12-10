// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DerivedDataBuildRemoteExecutor.h"

#include "Algo/Find.h"
#include "Containers/Queue.h"
#include "Containers/SharedString.h"
#include "DerivedDataBuild.h"
#include "DerivedDataBuildAction.h"
#include "DerivedDataBuildInputs.h"
#include "DerivedDataBuildOutput.h"
#include "DerivedDataBuildTypes.h"
#include "DerivedDataBuildWorker.h"
#include "DerivedDataRequest.h"
#include "DerivedDataRequestOwner.h"
#include "DerivedDataValue.h"
#include "Experimental/ZenServerInterface.h"
#include "Features/IModularFeatures.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Guid.h"
#include "Misc/Optional.h"
#include "Misc/PathViews.h"
#include "Misc/ScopeLock.h"
#include "Modules/ModuleManager.h"
#include "ProfilingDebugging/CountersTrace.h"
#include "Serialization/CompactBinaryPackage.h"
#include "Serialization/CompactBinaryValidation.h"
#include "Serialization/CompactBinaryWriter.h"
#include "Tasks/Task.h"
#include "Templates/Function.h"
#include "Trace/Trace.h"
#include "ZenServerHttp.h"

#include <atomic>

namespace UE::DerivedData
{

DEFINE_LOG_CATEGORY_STATIC(LogDerivedDataBuildRemoteExecutor, Log, All);

// =====================================================================================
// UE Trace channel and event definitions for DDC remote build executor.
//
// Two channels are exposed:
//   * DDCRemoteExecChannel - per-action state machine, worker registration, queue
//     submission, completion polling. Lightweight; safe to enable in long sessions.
//   * DDCRemoteExecPayloadChannel - emits action / worker descriptor bytes and result
//     main-object bytes. Useful for offline analysis. Opt in via
//     -trace=DDCRemoteExecChannel,DDCRemoteExecPayloadChannel.
//
// All events use NoSync since emission sites already serialize per-request state. The
// primary correlation key is RequestId, a sequential uint32 from the executor's
// NextRequestId counter.
// =====================================================================================

UE_TRACE_CHANNEL_DEFINE(DDCRemoteExecChannel,
	"DDC remote build executor: per-action state transitions, worker registration, queue submission, completion polling.")

UE_TRACE_CHANNEL_DEFINE(DDCRemoteExecPayloadChannel,
	"DDC remote build executor: action and worker descriptor bytes, plus result main-object bytes.")

namespace DDCRemoteExecTrace
{
	// Stage values match the natural order of the request state machine. Emitted with
	// RequestCancel so analysts can see which stage a cancellation interrupted.
	enum class EStage : uint8
	{
		HeuristicGate         = 0,
		WorkerCheck           = 1,
		WorkerObjectUpload    = 2,
		WorkerPackageUpload   = 3,
		ActionSubmit          = 4,
		ResultWait            = 5,
	};

	enum class EHeuristicReason : uint8
	{
		PreResolveFailed      = 0,
		InFlightLimitReached  = 1,
	};

	enum class EFinalStatus : uint8
	{
		Ok                    = 0,
		Error                 = 1,
		Cancel                = 2,
	};
}

UE_TRACE_EVENT_BEGIN(DDCRemoteExec, RequestBegin, NoSync)
	UE_TRACE_EVENT_FIELD(uint32, RequestId)
	UE_TRACE_EVENT_FIELD(UE::Trace::AnsiString, Function)
	UE_TRACE_EVENT_FIELD(UE::Trace::AnsiString, Name)
	UE_TRACE_EVENT_FIELD(uint32, InputCount)
	UE_TRACE_EVENT_FIELD(uint64, TotalInputBytes)
	UE_TRACE_EVENT_FIELD(uint8, Priority)
	UE_TRACE_EVENT_FIELD(uint8, QueueMode)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(DDCRemoteExec, HeuristicRejected, NoSync)
	UE_TRACE_EVENT_FIELD(uint32, RequestId)
	UE_TRACE_EVENT_FIELD(uint8, Reason)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(DDCRemoteExec, WorkerCheck, NoSync)
	UE_TRACE_EVENT_FIELD(uint32, RequestId)
	UE_TRACE_EVENT_FIELD(uint8[], WorkerHash)
	UE_TRACE_EVENT_FIELD(int32, HttpStatus)
	UE_TRACE_EVENT_FIELD(uint8, Existed)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(DDCRemoteExec, WorkerObjectUpload, NoSync)
	UE_TRACE_EVENT_FIELD(uint32, RequestId)
	UE_TRACE_EVENT_FIELD(uint8[], WorkerHash)
	UE_TRACE_EVENT_FIELD(uint32, ObjectBytes)
	UE_TRACE_EVENT_FIELD(uint32, NeedCount)
	UE_TRACE_EVENT_FIELD(int32, HttpStatus)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(DDCRemoteExec, WorkerPackageUpload, NoSync)
	UE_TRACE_EVENT_FIELD(uint32, RequestId)
	UE_TRACE_EVENT_FIELD(uint8[], WorkerHash)
	UE_TRACE_EVENT_FIELD(uint32, FilesUploaded)
	UE_TRACE_EVENT_FIELD(uint64, BytesUploaded)
	UE_TRACE_EVENT_FIELD(int32, HttpStatus)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(DDCRemoteExec, ActionSubmit, NoSync)
	UE_TRACE_EVENT_FIELD(uint32, RequestId)
	UE_TRACE_EVENT_FIELD(uint8[], ActionHash)
	UE_TRACE_EVENT_FIELD(uint64, PackageBytes)
	UE_TRACE_EVENT_FIELD(uint32, AttachmentCount)
	UE_TRACE_EVENT_FIELD(int32, HttpStatus)
	UE_TRACE_EVENT_FIELD(int32, Lsn)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(DDCRemoteExec, QueuePollCompleted, NoSync)
	UE_TRACE_EVENT_FIELD(uint8[], TokenPrefix)
	UE_TRACE_EVENT_FIELD(uint32, CompletedCount)
	UE_TRACE_EVENT_FIELD(int32, HttpStatus)
	UE_TRACE_EVENT_FIELD(uint64, DurationCycles)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(DDCRemoteExec, QueueExpired, NoSync)
	UE_TRACE_EVENT_FIELD(uint32, InFlightCount)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(DDCRemoteExec, ResultReceived, NoSync)
	UE_TRACE_EVENT_FIELD(uint32, RequestId)
	UE_TRACE_EVENT_FIELD(uint32, MainObjectBytes)
	UE_TRACE_EVENT_FIELD(uint32, AttachmentCount)
	UE_TRACE_EVENT_FIELD(uint64, AttachmentTotalBytes)
	UE_TRACE_EVENT_FIELD(int32, HttpStatus)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(DDCRemoteExec, RequestCancel, NoSync)
	UE_TRACE_EVENT_FIELD(uint32, RequestId)
	UE_TRACE_EVENT_FIELD(uint8, Stage)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(DDCRemoteExec, RequestEnd, NoSync)
	UE_TRACE_EVENT_FIELD(uint32, RequestId)
	UE_TRACE_EVENT_FIELD(uint8, FinalStatus)
	UE_TRACE_EVENT_FIELD(uint64, TotalCycles)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(DDCRemoteExec, WorkerDescriptorPayload, NoSync)
	UE_TRACE_EVENT_FIELD(uint32, RequestId)
	UE_TRACE_EVENT_FIELD(uint8[], WorkerHash)
	UE_TRACE_EVENT_FIELD(uint8[], Bytes)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(DDCRemoteExec, ActionDescriptorPayload, NoSync)
	UE_TRACE_EVENT_FIELD(uint32, RequestId)
	UE_TRACE_EVENT_FIELD(uint8[], ActionHash)
	UE_TRACE_EVENT_FIELD(uint8[], Bytes)
UE_TRACE_EVENT_END()

UE_TRACE_EVENT_BEGIN(DDCRemoteExec, ResultPayload, NoSync)
	UE_TRACE_EVENT_FIELD(uint32, RequestId)
	UE_TRACE_EVENT_FIELD(uint8[], Bytes)
	UE_TRACE_EVENT_FIELD(uint32, AttachmentCount)
	UE_TRACE_EVENT_FIELD(uint64, AttachmentTotalBytes)
UE_TRACE_EVENT_END()

class FRemoteBuildWorkerExecutor;

/**
 * This implements a remote execution interface for Derived Data Build
 * using Zen Structured Compute interfaces to get work done. 
 
 * All build actions are typically submitted to the same Zen server which 
 * is responsible for build outputs (Project Store) and local DDC. This Zen 
 * server is responsible for dispatching the work elsewhere but can also 
 * execute it locally when appropriate.
 * 
 * The current implementation uses the "legacy" REST API for simplicity,
 * but should be upgraded to use the new queue-oriented API as soon
 * as possible since that is more efficient and more flexible.
 * 
 */

/**
 * Thin client for the new queue-oriented Zen Structured Compute API.
 *
 * Endpoints used:
 *   POST   /compute/queues/remote                     (idempotent queue create)
 *   POST   /compute/queues/{token}/jobs?priority=N    (submit one action package)
 *   GET    /compute/queues/{token}/completed          (batched completion poll)
 *   GET    /compute/queues/{token}/jobs/{lsn}         (fetch one result package)
 *   POST   /compute/queues/{token}/drain              (graceful shutdown)
 *
 * The queue token is a 24-char lowercase hex OID returned by the create call. It is
 * idempotency-key-stable: re-creating with the same key returns the same token until the
 * queue is destroyed or expires (server-side ~15 min idle).
 *
 * All operations are blocking; callers run them off the main thread.
 */
class FZenQueueClient
{
public:
	enum class EPollResult
	{
		Ok,				// queue valid, results array populated (possibly empty)
		QueueExpired,	// queue token is no longer recognized; caller must EnsureQueue() and resubmit
		TransportFailure
	};

	FZenQueueClient(UE::Zen::FZenHttpRequestPool& InPool, FString InIdempotencyKey)
		: Pool(InPool)
		, IdempotencyKey(MoveTemp(InIdempotencyKey))
	{
	}

	bool HasQueue() const
	{
		FScopeLock Lock(&TokenLock);
		return !QueueToken.IsEmpty();
	}

	FString GetQueueTokenForLogging() const
	{
		FScopeLock Lock(&TokenLock);
		return QueueToken;
	}

	// Copies up to 8 bytes of the (hex) queue token into OutPrefix; remaining bytes are zeroed
	// if the token is shorter or unset. Used by trace events as a compact correlation key.
	void CopyQueueTokenPrefix(uint8 OutPrefix[8]) const
	{
		FScopeLock Lock(&TokenLock);
		const int32 Copy = FMath::Min(8, QueueToken.Len());
		for (int32 i = 0; i < Copy; ++i)
		{
			OutPrefix[i] = (uint8)QueueToken[i];
		}
		for (int32 i = Copy; i < 8; ++i)
		{
			OutPrefix[i] = 0;
		}
	}

	// Establish a queue token. Safe to call repeatedly; no-op if a token is already cached
	// unless bForce is set. Returns true on success.
	bool EnsureQueue(bool bForce = false);

	// Invalidate the cached token (e.g. after observing a 404 from a queue-scoped endpoint).
	void InvalidateQueue()
	{
		FScopeLock Lock(&TokenLock);
		QueueToken.Reset();
		QueueId = -1;
	}

	// Submit a single action package. The package's main object is the action descriptor;
	// attachments are the input values. On success populates OutLsn and returns true.
	// On failure (transport, HTTP error, missing queue) returns false.
	bool SubmitAction(const FCbPackage& ActionPackage, EPriority Priority, int32& OutLsn);

	// Poll for completed actions in this queue. On Ok, OutCompletedLsns is populated (may be empty).
	// On QueueExpired the cached token has been invalidated; caller must EnsureQueue and resubmit.
	EPollResult PollCompleted(TArray<int32>& OutCompletedLsns);

	// Fetch the result package for an LSN that PollCompleted reported as completed.
	// Returns true on 200 OK with a populated package; false on any other status.
	bool FetchResult(int32 Lsn, FCbPackage& OutPackage);

	// Best-effort graceful drain. Idempotent. Should be called on shutdown.
	void Drain();

private:
	UE::Zen::FZenHttpRequestPool& Pool;
	const FString IdempotencyKey;

	mutable FCriticalSection TokenLock;
	FString QueueToken;	// 24-char lowercase hex; empty if not yet established
	int32 QueueId = -1;

	// Builds the queue-scoped URI prefix "/compute/queues/{token}". Returns false if no token.
	bool BuildQueueUri(TStringBuilder<128>& OutUri) const;
};

class FRemoteBuildExecutionRequest final : public FRequestBase
{
public:
	FRemoteBuildExecutionRequest(
		FRemoteBuildWorkerExecutor& InExecutor,
		uint32 InRequestId,
		const FBuildAction& Action,
		const FOptionalBuildInputs& Inputs,
		const FBuildPolicy& Policy,
		const FBuildWorker& Worker,
		IBuild& BuildSystem,
		IRequestOwner& Owner,
		FOnBuildWorkerActionComplete&& OnComplete);

	~FRemoteBuildExecutionRequest() final;

	// IRequest interface
	void SetPriority(EPriority Priority) final
	{
	}

	void Cancel() final
	{
		bCancelPending.store(true, std::memory_order_relaxed);
		Wait();
	}

	void Wait() final
	{
		CompletionEvent->Wait();
	}

private:

	struct FRemoteExecutionState
	{
		const FBuildAction& BuildAction;
		const FOptionalBuildInputs& BuildInputs;
		const FBuildWorker& BuildWorker;
		IBuild& BuildSystem;
		IRequestOwner& Owner;
		FBuildPolicy BuildPolicy;

		FIoHash WorkerDescriptionId;
		FIoHash ActionId;

		FCbObject WorkerDescriptor;
		FCbObject Action;

		// Step 1: Query if worker exists
		// Step 1a: Post Worker object
		// Step 1b: Post Worker package which contains missing blobs
		// Step 2: Post Action object
		// Step 2a: Post Action package which contains missing blobs
		// Step 3: Wait for results, return Package

		UE::Zen::FZenHttpRequest::Result Result;
		int ResponseCode;
		TSet<FIoHash> NeedHashes;
		FCbPackage ResultPackage;
	};

	FRemoteExecutionState State;
	FOnBuildWorkerActionComplete CompletionCallback;
	FRemoteBuildWorkerExecutor& Executor;
	FEventRef CompletionEvent{EEventMode::ManualReset};
	std::atomic<bool> bCancelPending;
	bool bHeuristicBuildStarted;

	// Queue-mode state. When true, the action submission and result polling go through the
	// new Zen queue API instead of the legacy per-action endpoints. Captured at construction
	// time so a mid-flight executor flag flip cannot split a single request between paths.
	const bool bUseQueueApi;
	int32 QueueLsn = -1;

	// Cycle counter at the moment the action was successfully submitted to the queue. 0 means
	// not yet submitted. Read by the executor's polling thread under InFlightLock to enforce
	// a client-side per-request deadline (catches actions whose LSN is never reported on the
	// /completed endpoint, e.g. server-side worker crashes).
	uint64 SubmissionCycles = 0;

	// UE Trace correlation. RequestId is assigned by the executor at Build()-entry time and
	// is the primary key tying together all DDCRemoteExec* events for this request.
	// BeginCycles is captured in the ctor for RequestEnd's TotalCycles field. LastStage
	// is updated as the request transitions and emitted with RequestCancel; it is atomic
	// because the polling thread's cancellation sweep may observe it from another thread.
	// FinalStatus is set by terminal handlers (DeliverBuildOutput/DeliverError/DeliverCancel
	// and the legacy IsResult/IsResponseOk paths) just before calling Owner.End.
	const uint32 RequestId;
	const uint64 BeginCycles;
	std::atomic<uint8> LastStage{(uint8)DDCRemoteExecTrace::EStage::HeuristicGate};
	uint8 FinalStatus = (uint8)DDCRemoteExecTrace::EFinalStatus::Error;

	// General utility methods
	static FCbObject BuildWorkerDescriptor(const FBuildWorker& Worker, const int TimeoutSeconds);
	void PrepareActionForPost();
	FCbPackage BuildActionPackage();

	bool ProcessCancellation();
	bool IsResultOk(const UE::Zen::FZenHttpRequest::Result& Result, const TCHAR* OperationDesc);
	bool IsResponseOk(const int ResponseCode, const TCHAR* OperationDesc);

	// Async steps (legacy path)
	void DetermineIfWorkerExists_Async();
	void PostWorkerObject_Async();
	void PostWorkerPackage_Async();
	void PostActionObject_Async();
	void PostActionPackage_Async();
	void GetResultPackage_Async();

	void QueueGetResultPackage();

	// Branch point shared by both paths: invoked once the worker is confirmed/uploaded.
	void BeginActionSubmission();

	// Async steps (queue path)
	void SubmitActionToQueue_Async();

	// Post-step flow
	void OnWorkerExistsDetermined(const UE::Zen::FZenHttpRequest::Result& Result);
	void OnPostWorkerObjectComplete(const UE::Zen::FZenHttpRequest::Result& Result);
	void OnPostWorkerPackageComplete(const UE::Zen::FZenHttpRequest::Result& Result);
	void OnPostActionObjectComplete(const UE::Zen::FZenHttpRequest::Result& Result);
	void OnPostActionPackageComplete(const UE::Zen::FZenHttpRequest::Result& Result);
	void OnGetResultPackageComplete(const UE::Zen::FZenHttpRequest::Result& Result);

	// Decode the result FCbPackage and invoke the completion callback with the build output.
	// Used by both the legacy result handler and the queue-mode polling thread.
	void DeliverBuildOutput();

	// Helpers used by the queue-mode polling thread to terminate a request from outside the
	// normal completion path. Both call Owner.End and trigger the completion event.
	void DeliverError(const TCHAR* Reason);
	void DeliverCancel();

	// Called by the executor's polling thread when a fetched result package is available for
	// this request's LSN. Performs cancellation and decode-and-deliver inline (the polling
	// thread has already paid the HTTP cost via FetchResult).
	void OnQueueResultReceived(FCbPackage&& Package);

	friend class FRemoteBuildWorkerExecutor;
};

class FRemoteBuildWorkerExecutor final: public IBuildWorkerExecutor, FRunnable
{
public:
	FRemoteBuildWorkerExecutor()
	: GlobalExecutionTimeoutSeconds(-1)
	, bEnabled(false)
	{
		check(IsInGameThread()); // initialization from the main thread is expected to allow config reading for the limiting heuristics
		check(GConfig && GConfig->IsReadyForUse());

		bool bConfigEnabled = false;
		GConfig->GetBool(TEXT("DerivedDataBuildRemoteExecutor"), TEXT("bEnabled"), bConfigEnabled, GEngineIni);
		GConfig->GetBool(TEXT("DerivedDataBuildRemoteExecutor"), TEXT("bContentNegotiationEnabled"), bContentNegotiationEnabled, GEngineIni);
		GConfig->GetBool(TEXT("DerivedDataBuildRemoteExecutor"), TEXT("bUseQueueApi"), bUseQueueApi, GEngineIni);
		GConfig->GetInt(TEXT("DerivedDataBuildRemoteExecutor"), TEXT("GlobalExecutionTimeoutSeconds"), GlobalExecutionTimeoutSeconds, GEngineIni);
		GConfig->GetInt(TEXT("DerivedDataBuildRemoteExecutor"), TEXT("QueueRequestTimeoutSeconds"), QueueRequestTimeoutSeconds, GEngineIni);

		if (bConfigEnabled || FParse::Param(FCommandLine::Get(), TEXT("DDC2RemoteExecution")))
		{
			ScopeZenService = MakeUnique<UE::Zen::FScopeZenService>();
			UE::Zen::FZenServiceInstance& ZenServiceInstance = ScopeZenService->GetInstance();
			if (ZenServiceInstance.IsServiceRunning())
			{

				ProcessingThreadEvent = FPlatformProcess::GetSynchEventFromPool(/* bIsManualReset = */ false);
				ProcessingThread = TUniquePtr<FRunnableThread>(FRunnableThread::Create(this, TEXT("FRemoteBuildWorkerExecutor"), 0, TPri_BelowNormal));
				bEnabled = ProcessingThread.IsValid();
			}

			if (bEnabled)
			{
				RequestPool = MakeUnique<UE::Zen::FZenHttpRequestPool>(ZenServiceInstance.GetEndpoint());

				if (bUseQueueApi)
				{
					// Idempotency key is per-editor-instance; surviving the same process keeps
					// the same queue (helpful across executor reconstruction). A new editor
					// process gets a fresh queue.
					FString IdempotencyKey = FApp::GetInstanceId().ToString(EGuidFormats::DigitsWithHyphens);
					QueueClient = MakeUnique<FZenQueueClient>(*RequestPool, MoveTemp(IdempotencyKey));

					if (QueueClient->EnsureQueue())
					{
						const uint64 NewCreates = Stats.TotalQueueCreates.fetch_add(1, std::memory_order_relaxed) + 1;
						TRACE_INT_VALUE(TEXT("DDCRemoteExec::TotalQueueCreates"), int64(NewCreates));
						UE_LOGF(LogDerivedDataBuildRemoteExecutor, Display,
							"DDC remote build executor using queue API (token=%ls)",
							*QueueClient->GetQueueTokenForLogging());
					}
					else
					{
						UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning,
							"DDC remote build executor: queue API requested but queue create failed; falling back to legacy per-action API for this session");
						QueueClient.Reset();
						bUseQueueApi = false;
					}
				}

				IModularFeatures::Get().RegisterModularFeature(IBuildWorkerExecutor::FeatureName, this);
			}
			else
			{
				// Cleanup: bEnabled is false because ProcessingThread is null/invalid (or was
				// never created because the service wasn't running). Only release what was
				// actually allocated; ProcessingThreadEvent may be nullptr if we never reached
				// the IsServiceRunning() branch.
				bProcessingThreadRunning = false;
				if (ProcessingThreadEvent != nullptr)
				{
					FPlatformProcess::ReturnSynchEventToPool(ProcessingThreadEvent);
					ProcessingThreadEvent = nullptr;
				}
				ScopeZenService.Reset();
			}
		}

	}

	virtual ~FRemoteBuildWorkerExecutor()
	{
		if (bEnabled)
		{
			IModularFeatures::Get().UnregisterModularFeature(IBuildWorkerExecutor::FeatureName, this);
			bProcessingThreadRunning = false;
			ProcessingThreadEvent->Trigger();
			ProcessingThread->WaitForCompletion();
			FPlatformProcess::ReturnSynchEventToPool(ProcessingThreadEvent);

			// Drain the server-side queue last so the polling thread is guaranteed quiesced
			// before we issue the drain. Drain itself is best-effort and never blocks long.
			if (QueueClient.IsValid())
			{
				QueueClient->Drain();
			}
		}
	}

	void Build(
		const FBuildAction& Action,
		const FOptionalBuildInputs& Inputs,
		const FBuildPolicy& Policy,
		const FBuildWorker& Worker,
		IBuild& BuildSystem,
		IRequestOwner& Owner,
		FOnBuildWorkerActionComplete&& OnComplete) final
	{
		// Allocate a request id up front so HeuristicRejected events can correlate with
		// any later RequestEnd (in the rare case Build is called more than once for the
		// same logical action). Successful builds pass this id into the request ctor.
		const uint32 NewRequestId = NextRequestId.fetch_add(1, std::memory_order_relaxed);

		{
			TArray<FUtf8StringView> MissingInputs;
			uint64 TotalInputSize = 0;
			uint64 TotalMissingInputSize = 0;

			Action.IterateInputs([&MissingInputs, &Inputs, &TotalInputSize, &TotalMissingInputSize] (FUtf8StringView Key, const FIoHash& RawHash, uint64 RawSize)
				{
					if (Inputs.IsNull() || Inputs.Get().FindInput(Key).IsNull())
					{
						MissingInputs.Emplace(Key);
						TotalMissingInputSize += RawSize;
					}
					TotalInputSize += RawSize;
				});

			if (!LimitingHeuristics.PassesPreResolveRequirements(TotalInputSize, TotalMissingInputSize))
			{
				UE_TRACE_LOG(DDCRemoteExec, HeuristicRejected, DDCRemoteExecChannel)
					<< HeuristicRejected.RequestId(NewRequestId)
					<< HeuristicRejected.Reason((uint8)DDCRemoteExecTrace::EHeuristicReason::PreResolveFailed);
				OnComplete({Action.GetKey(), {}, {}, EStatus::Error});
				return;
			}

			if (!MissingInputs.IsEmpty())
			{
				OnComplete({Action.GetKey(), {}, MissingInputs, EStatus::Ok});
				return;
			}
		}

		new FRemoteBuildExecutionRequest(*this, NewRequestId, Action, Inputs, Policy, Worker, BuildSystem, Owner, MoveTemp(OnComplete));
	}

	TConstArrayView<FUtf8StringView> GetHostPlatforms() const final
	{
		static constexpr FUtf8StringView HostPlatforms[]{UTF8TEXTVIEW("Win64"), UTF8TEXTVIEW("Linux"), UTF8TEXTVIEW("Mac")};
		return HostPlatforms;
	}

	void DumpStats()
	{
		if (Stats.TotalRemoteBuilds.load() == 0)
		{
			return;
		}

		Stats.Dump();
	}

	uint32 Run() final
	{
		bProcessingThreadRunning = true;
		while (bProcessingThreadRunning)
		{
			if (bUseQueueApi)
			{
				// Queue mode: tick the polling loop directly. No event-wait - submission is
				// handled by request threads via SubmitToQueue, and we self-pace via Sleep.
				TickQueueMode();
				if (bProcessingThreadRunning)
				{
					// Adaptive: 250ms when in-flight work exists, 2s when idle. Bounded so the
					// queue stays under the server's 15-min idle expiry.
					bool bHasInFlight;
					{
						FScopeLock Lock(&InFlightLock);
						bHasInFlight = InFlightByLsn.Num() > 0;
					}
					FPlatformProcess::Sleep(bHasInFlight ? 0.25f : 2.0f);
				}
			}
			else
			{
				ProcessingThreadEvent->Wait();
				TUniqueFunction<void(bool)> Function;
				while (PendingRequests.Dequeue(Function))
				{
					Function(true);
				}
				if (bProcessingThreadRunning)
				{
					FPlatformProcess::Sleep(1.0f);
				}
			}
		}
		return 0;
	}

	void Stop() final
	{
		bProcessingThreadRunning = false;
		// Wake queue-mode tick out of its event-less sleep early. (Sleep() is interruptible by
		// nothing, but the next tick will observe bProcessingThreadRunning and exit.) For
		// legacy mode, also trigger the wait event so it doesn't block forever.
		if (ProcessingThreadEvent != nullptr)
		{
			ProcessingThreadEvent->Trigger();
		}
	}

	void Exit() final
	{
		TUniqueFunction<void(bool)> Function;
		while (PendingRequests.Dequeue(Function))
		{
			Function(false);
		}

		// Cancel any in-flight queue-mode requests so their owners don't hang on Wait().
		if (bUseQueueApi)
		{
			TArray<FRemoteBuildExecutionRequest*> ToCancel;
			{
				FScopeLock Lock(&InFlightLock);
				InFlightByLsn.GenerateValueArray(ToCancel);
				InFlightByLsn.Empty();
			}
			for (FRemoteBuildExecutionRequest* Request : ToCancel)
			{
				Request->DeliverCancel();
			}
		}
	}

	void AddResultWaitRequest(TUniqueFunction<void(bool)>&& Function)
	{
		PendingRequests.Enqueue(MoveTemp(Function));
		ProcessingThreadEvent->Trigger();
	}

	bool IsContentNegotiationEnabled() const
	{
		return bContentNegotiationEnabled;
	}

private:
	struct FStats
	{
		std::atomic<uint64> TotalRemoteBuilds{0};
		std::atomic<uint32> InFlightRemoteBuilds{0};

		std::atomic<uint64> TotalSuccessfulRemoteBuilds{0};
		std::atomic<uint64> TotalTimedOutRemoteBuilds{0};
		std::atomic<uint64> TotalErroredRemoteBuilds{0};
		std::atomic<uint64> TotalCancelledRemoteBuilds{0};

		struct FBlobStat
		{
			std::atomic<uint64> Quantity{0};
			std::atomic<uint64> Bytes{0};

			void AddBlob(uint64 InBytes)
			{
				Quantity.fetch_add(1, std::memory_order_relaxed);
				Bytes.fetch_add(InBytes, std::memory_order_relaxed);
			}
		};
		FBlobStat TotalWorkerObjectsUploaded;
		FBlobStat TotalWorkerPackagesUploaded;
		FBlobStat TotalActionObjectsUploaded;
		FBlobStat TotalActionPackagesUploaded;

		FBlobStat TotalObjectsDownloaded;
		FBlobStat TotalPackagesDownloaded;

		// Queue-mode counters. All zero unless bUseQueueApi is set.
		std::atomic<uint64> TotalQueueCreates{0};
		std::atomic<uint64> TotalQueueExpiries{0};
		std::atomic<uint64> TotalCompletedPolls{0};
		std::atomic<uint64> TotalLsnsCompleted{0};
		std::atomic<uint64> TotalSubmitFailures{0};
		std::atomic<uint64> TotalQueueTimeouts{0};

		void Dump()
		{
			UE_LOGF(LogDerivedDataBuildRemoteExecutor, Display, "");
			UE_LOGF(LogDerivedDataBuildRemoteExecutor, Display, "DDC Remote Execution Stats");
			UE_LOGF(LogDerivedDataBuildRemoteExecutor, Display, "==========================");
			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Total remote builds"), TotalRemoteBuilds.load());
			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Successful remote builds"), TotalSuccessfulRemoteBuilds.load());
			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Timed out remote builds"), TotalTimedOutRemoteBuilds.load());
			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Errored remote builds"), TotalErroredRemoteBuilds.load());
			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Cancelled remote builds"), TotalCancelledRemoteBuilds.load());

			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Uploaded worker objects (quantity)"), TotalWorkerObjectsUploaded.Quantity.load());
			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Uploaded worker objects (KB)"), TotalWorkerObjectsUploaded.Bytes.load()/1024);
			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Uploaded worker packages (quantity)"), TotalWorkerPackagesUploaded.Quantity.load());
			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Uploaded worker packages (KB)"), TotalWorkerPackagesUploaded.Bytes.load() / 1024);

			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Uploaded action objects (quantity)"), TotalActionObjectsUploaded.Quantity.load());
			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Uploaded action objects (KB)"), TotalActionObjectsUploaded.Bytes.load() / 1024);
			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Uploaded action packages (quantity)"), TotalActionPackagesUploaded.Quantity.load());
			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Uploaded action packages (KB)"), TotalActionPackagesUploaded.Bytes.load() / 1024);

			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Downloaded packages (quantity)"), TotalPackagesDownloaded.Quantity.load());
			UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Downloaded packages (KB)"), TotalPackagesDownloaded.Bytes.load() / 1024);

			if (TotalQueueCreates.load() > 0)
			{
				UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Queue creates"), TotalQueueCreates.load());
				UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Queue expiries observed"), TotalQueueExpiries.load());
				UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Completed polls"), TotalCompletedPolls.load());
				UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("LSNs completed"), TotalLsnsCompleted.load());
				UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Submit failures"), TotalSubmitFailures.load());
				UE_LOG(LogDerivedDataBuildRemoteExecutor, Display, TEXT("%-36s=%10") UINT64_FMT, TEXT("Queue timeouts"), TotalQueueTimeouts.load());
			}
		}
	};

	// Temporary heuristics until a scheduler makes higher level decisions about how to limit remote execution of builds
	class FLimitingHeuristics
	{
	public:
		FLimitingHeuristics()
		{
			check(IsInGameThread()); // initialization from the main thread is expected to allow config reading for the limiting heuristics
			check(GConfig && GConfig->IsReadyForUse());
			const TCHAR* Section = TEXT("DerivedDataBuildRemoteExecutor.LimitingHeuristics");
			GConfig->GetBool(Section, TEXT("bEnableLimits"), bEnableLimits, GEngineIni);

			int32 SignedMaxTotalRemoteBuilds{MAX_int32};
			GConfig->GetInt(Section, TEXT("MaxTotalRemoteBuilds"), SignedMaxTotalRemoteBuilds, GEngineIni);
			if ((SignedMaxTotalRemoteBuilds >= 0) && (SignedMaxTotalRemoteBuilds < MAX_int32))
			{
				MaxTotalRemoteBuilds = (uint64)SignedMaxTotalRemoteBuilds;
			}

			int32 SignedMaxInFlightRemoteBuilds{MAX_int32};
			GConfig->GetInt(Section, TEXT("MaxInFlightRemoteBuilds"), SignedMaxInFlightRemoteBuilds, GEngineIni);
			if ((SignedMaxInFlightRemoteBuilds >= 0) && (SignedMaxInFlightRemoteBuilds < MAX_int32))
			{
				MaxInFlightRemoteBuilds = (uint32)SignedMaxInFlightRemoteBuilds;
			}

			int32 SignedMinInputSizeForRemoteBuilds{0};
			GConfig->GetInt(Section, TEXT("MinInputSizeForRemoteBuilds"), SignedMinInputSizeForRemoteBuilds, GEngineIni);
			if ((SignedMinInputSizeForRemoteBuilds >= 0) && (SignedMinInputSizeForRemoteBuilds < MAX_int32))
			{
				MinInputSizeForRemoteBuilds = (uint64)SignedMinInputSizeForRemoteBuilds;
			}

			int32 SignedMaxInputSizeForRemoteBuilds{MAX_int32};
			GConfig->GetInt(Section, TEXT("MaxInputSizeForRemoteBuilds"), SignedMaxInputSizeForRemoteBuilds, GEngineIni);
			if ((SignedMaxInputSizeForRemoteBuilds >= 0) && (SignedMaxInputSizeForRemoteBuilds < MAX_int32))
			{
				MaxInputSizeForRemoteBuilds = (uint64)SignedMaxInputSizeForRemoteBuilds;
			}

			int32 SignedMaxMissingInputSizeForRemoteBuilds{MAX_int32};
			GConfig->GetInt(Section, TEXT("MaxMissingInputSizeForRemoteBuilds"), SignedMaxMissingInputSizeForRemoteBuilds, GEngineIni);
			if ((SignedMaxMissingInputSizeForRemoteBuilds >= 0) && (SignedMaxMissingInputSizeForRemoteBuilds < MAX_int32))
			{
				MaxMissingInputSizeForRemoteBuilds = (uint64)SignedMaxMissingInputSizeForRemoteBuilds;
			}
		}

		bool PassesPreResolveRequirements(uint64 InputSize, uint64 MissingInputSize)
		{
			if (!bEnableLimits)
			{
				return true;
			}

			if (InputSize < MinInputSizeForRemoteBuilds)
			{
				return false;
			}

			if (InputSize > MaxInputSizeForRemoteBuilds)
			{
				return false;
			}

			if (MissingInputSize > MaxMissingInputSizeForRemoteBuilds)
			{
				return false;
			}

			return true;
		}

		bool TryStartNewBuild(FStats& InStats)
		{
			// Increment unconditionally so the stats dump shows traffic even when limits are
			// disabled. The pre-add value returned by fetch_add is unique per-thread, which is
			// what the limit check below relies on; rejected builds decrement back to net-zero.
			const uint64 PrevTotal = InStats.TotalRemoteBuilds.fetch_add(1, std::memory_order_relaxed);

			if (!bEnableLimits)
			{
				return true;
			}

			if (PrevTotal >= MaxTotalRemoteBuilds)
			{
				InStats.TotalRemoteBuilds.fetch_sub(1, std::memory_order_relaxed);
				return false;
			}

			if ((InStats.InFlightRemoteBuilds.fetch_add(1, std::memory_order_relaxed) >= MaxInFlightRemoteBuilds))
			{
				InStats.TotalRemoteBuilds.fetch_sub(1, std::memory_order_relaxed);
				InStats.InFlightRemoteBuilds.fetch_sub(1, std::memory_order_relaxed);
				return false;
			}

			return true;
		}

		void FinishBuild(FStats& InStats)
		{
			InStats.InFlightRemoteBuilds.fetch_sub(1, std::memory_order_relaxed);
		}

	private:
		uint64 MaxTotalRemoteBuilds{MAX_uint64};
		uint32 MaxInFlightRemoteBuilds{MAX_uint32};
		uint64 MinInputSizeForRemoteBuilds{0};
		uint64 MaxInputSizeForRemoteBuilds{MAX_uint64};
		uint64 MaxMissingInputSizeForRemoteBuilds{MAX_uint64};
		bool bEnableLimits{false};
	};

	friend class FRemoteBuildExecutionRequest;

	// Queue-mode helpers, called from the request and from the polling thread.
	void RegisterInFlight(int32 Lsn, FRemoteBuildExecutionRequest* Request);
	void UnregisterInFlight(int32 Lsn);

	// One iteration of the queue-mode polling thread body. Sweeps cancelled requests, polls
	// for completed LSNs, and dispatches result fetches.
	void TickQueueMode();

	FStats Stats;
	FLimitingHeuristics LimitingHeuristics;
	TUniquePtr<FRunnableThread> ProcessingThread;
	FEvent* ProcessingThreadEvent = nullptr;
	TQueue<TUniqueFunction<void(bool)>, EQueueMode::Mpsc> PendingRequests;
	int GlobalExecutionTimeoutSeconds;
	int QueueRequestTimeoutSeconds = 1800; // client-side per-request deadline; -1 disables. Default 30 min.
	TUniquePtr<UE::Zen::FScopeZenService> ScopeZenService;
	TUniquePtr<UE::Zen::FZenHttpRequestPool> RequestPool;
	bool bEnabled;
	bool bContentNegotiationEnabled = false;
	bool bUseQueueApi = false;
	std::atomic<bool> bProcessingThreadRunning;

	TUniquePtr<FZenQueueClient> QueueClient;
	FCriticalSection InFlightLock;
	TMap<int32, FRemoteBuildExecutionRequest*> InFlightByLsn;

	// Sequential id source for trace event correlation. 0 is reserved for "unset"; first
	// request gets 1. uint32 wraps around at 4 billion, which we will never see.
	std::atomic<uint32> NextRequestId{1};

	// Live count of requests that have passed all heuristic gates and not yet been
	// destroyed. Tracked here (rather than via FStats.InFlightRemoteBuilds) because the
	// FStats counter is only updated when LimitingHeuristics.bEnableLimits is true, which
	// makes it unreliable as a trace gauge. Emitted as the DDCRemoteExec::InFlight counter.
	std::atomic<int32> InFlightCount{0};
};

FRemoteBuildExecutionRequest::FRemoteBuildExecutionRequest(
	FRemoteBuildWorkerExecutor& InExecutor,
	uint32 InRequestId,
	const FBuildAction& Action,
	const FOptionalBuildInputs& Inputs,
	const FBuildPolicy& Policy,
	const FBuildWorker& Worker,
	IBuild& BuildSystem,
	IRequestOwner& Owner,
	FOnBuildWorkerActionComplete&& OnComplete)
: State{Action, Inputs, Worker, BuildSystem, Owner, Policy}
, CompletionCallback(MoveTemp(OnComplete))
, Executor(InExecutor)
, bCancelPending(false)
, bHeuristicBuildStarted(false)
, bUseQueueApi(InExecutor.bUseQueueApi)
, RequestId(InRequestId)
, BeginCycles(FPlatformTime::Cycles64())
{
	Owner.Begin(this);

	// Emit RequestBegin. Recompute input count/bytes inside the channel-enabled gate so
	// the iteration cost is paid only when tracing is active.
	if (UE_TRACE_CHANNELEXPR_IS_ENABLED(DDCRemoteExecChannel))
	{
		uint32 InputCount = 0;
		uint64 InputBytes = 0;
		Action.IterateInputs([&InputCount, &InputBytes](FUtf8StringView, const FIoHash&, uint64 RawSize)
			{
				++InputCount;
				InputBytes += RawSize;
			});

		const FUtf8StringView FunctionView = Action.GetFunction();
		const FSharedString& Name = Action.GetName();
		auto NameUtf8 = StringCast<UTF8CHAR>(*Name, Name.Len());
		UE_TRACE_LOG(DDCRemoteExec, RequestBegin, DDCRemoteExecChannel)
			<< RequestBegin.RequestId(RequestId)
			<< RequestBegin.Function(reinterpret_cast<const ANSICHAR*>(FunctionView.GetData()), uint32(FunctionView.Len()))
			<< RequestBegin.Name(reinterpret_cast<const ANSICHAR*>(NameUtf8.Get()), uint32(NameUtf8.Length()))
			<< RequestBegin.InputCount(InputCount)
			<< RequestBegin.TotalInputBytes(InputBytes)
			<< RequestBegin.Priority((uint8)Owner.GetPriority())
			<< RequestBegin.QueueMode(bUseQueueApi ? 1 : 0);
	}

	if (!Executor.LimitingHeuristics.TryStartNewBuild(Executor.Stats))
	{
		UE_TRACE_LOG(DDCRemoteExec, HeuristicRejected, DDCRemoteExecChannel)
			<< HeuristicRejected.RequestId(RequestId)
			<< HeuristicRejected.Reason((uint8)DDCRemoteExecTrace::EHeuristicReason::InFlightLimitReached);

		State.Owner.End(this, [this]
			{
				CompletionCallback({ State.BuildAction.GetKey(), {}, {}, EStatus::Error });
				CompletionEvent->Trigger();
			});
		return;
	}

	bHeuristicBuildStarted = true;

	const int32 NewInFlight = Executor.InFlightCount.fetch_add(1, std::memory_order_relaxed) + 1;
	TRACE_INT_VALUE(TEXT("DDCRemoteExec::InFlight"), NewInFlight);
	TRACE_INT_VALUE(TEXT("DDCRemoteExec::TotalRemoteBuilds"), int64(Executor.Stats.TotalRemoteBuilds.load(std::memory_order_relaxed)));

	DetermineIfWorkerExists_Async();
}

FRemoteBuildExecutionRequest::~FRemoteBuildExecutionRequest()
{
	// Defensive: in queue mode the request must be removed from the executor's LSN map before
	// destruction. The completion / cancellation paths handle this; this is a safety net for
	// any flow that drops the request without going through those paths.
	if (bUseQueueApi && QueueLsn != -1)
	{
		Executor.UnregisterInFlight(QueueLsn);
	}

	UE_TRACE_LOG(DDCRemoteExec, RequestEnd, DDCRemoteExecChannel)
		<< RequestEnd.RequestId(RequestId)
		<< RequestEnd.FinalStatus(FinalStatus)
		<< RequestEnd.TotalCycles(FPlatformTime::Cycles64() - BeginCycles);

	if (bHeuristicBuildStarted)
	{
		Executor.LimitingHeuristics.FinishBuild(Executor.Stats);
		const int32 NewInFlight = Executor.InFlightCount.fetch_sub(1, std::memory_order_relaxed) - 1;
		TRACE_INT_VALUE(TEXT("DDCRemoteExec::InFlight"), NewInFlight);
	}
}

FCbObject FRemoteBuildExecutionRequest::BuildWorkerDescriptor(const FBuildWorker& Worker, const int TimeoutSeconds)
{
	FCbWriter WorkerDescriptor;
	WorkerDescriptor.BeginObject();

	WorkerDescriptor.AddString(ANSITEXTVIEW("name"), Worker.GetName());
	WorkerDescriptor.AddString(ANSITEXTVIEW("path"), Worker.GetPath());
	WorkerDescriptor.AddString(ANSITEXTVIEW("host"), Worker.GetHostPlatform());
	WorkerDescriptor.AddUuid(ANSITEXTVIEW("buildsystem_version"), Worker.GetBuildSystemVersion());
	WorkerDescriptor.AddInteger(ANSITEXTVIEW("timeout"), TimeoutSeconds);
	WorkerDescriptor.AddInteger(ANSITEXTVIEW("cores"), 1);
	//WorkerDescriptor.AddInteger(ANSITEXTVIEW("memory"), 1 * 1024 * 1024 * 1024);

	WorkerDescriptor.BeginArray(ANSITEXTVIEW("environment"));
	Worker.IterateEnvironment([&WorkerDescriptor](FUtf8StringView Name, FUtf8StringView Value)
		{
			WorkerDescriptor.AddString(WriteToUtf8String<256>(Name, "=", Value));
		});
	WorkerDescriptor.EndArray();

	WorkerDescriptor.BeginArray(ANSITEXTVIEW("executables"));
	Worker.IterateExecutables([&WorkerDescriptor](FUtf8StringView Key, const FIoHash& RawHash, uint64 RawSize)
		{
			WorkerDescriptor.BeginObject();
			WorkerDescriptor.AddString(ANSITEXTVIEW("name"), Key);
			WorkerDescriptor.AddBinaryAttachment(ANSITEXTVIEW("hash"), RawHash);
			WorkerDescriptor.AddInteger(ANSITEXTVIEW("size"), RawSize);
			WorkerDescriptor.EndObject();
		});
	WorkerDescriptor.EndArray();

	WorkerDescriptor.BeginArray("files");
	Worker.IterateFiles([&WorkerDescriptor](FUtf8StringView Key, const FIoHash& RawHash, uint64 RawSize)
		{
			WorkerDescriptor.BeginObject();
			WorkerDescriptor.AddString(ANSITEXTVIEW("name"), Key);
			WorkerDescriptor.AddBinaryAttachment(ANSITEXTVIEW("hash"), RawHash);
			WorkerDescriptor.AddInteger(ANSITEXTVIEW("size"), RawSize);
			WorkerDescriptor.EndObject();
		});
	WorkerDescriptor.EndArray();

	WorkerDescriptor.BeginArray(ANSITEXTVIEW("dirs"));
	WorkerDescriptor.AddString(WriteToString<256>("Engine/Binaries/", Worker.GetHostPlatform()));
	WorkerDescriptor.EndArray();

	WorkerDescriptor.BeginArray(ANSITEXTVIEW("functions"));
	Worker.IterateFunctions([&WorkerDescriptor](FUtf8StringView Name, const FGuid& Version)
		{
			WorkerDescriptor.BeginObject();
			WorkerDescriptor.AddString(ANSITEXTVIEW("name"), Name);
			WorkerDescriptor.AddUuid(ANSITEXTVIEW("version"), Version);
			WorkerDescriptor.EndObject();
		});
	WorkerDescriptor.EndArray();

	WorkerDescriptor.EndObject();

	return WorkerDescriptor.Save().AsObject();
}

bool FRemoteBuildExecutionRequest::ProcessCancellation()
{
	if (bCancelPending.load(std::memory_order_relaxed))
	{
		UE_TRACE_LOG(DDCRemoteExec, RequestCancel, DDCRemoteExecChannel)
			<< RequestCancel.RequestId(RequestId)
			<< RequestCancel.Stage(LastStage.load(std::memory_order_relaxed));

		const uint64 NewCancelled = Executor.Stats.TotalCancelledRemoteBuilds.fetch_add(1, std::memory_order_relaxed) + 1;
		TRACE_INT_VALUE(TEXT("DDCRemoteExec::TotalCancelled"), int64(NewCancelled));

		FinalStatus = (uint8)DDCRemoteExecTrace::EFinalStatus::Cancel;
		State.Owner.End(this, [this]
		{
			CompletionCallback({State.BuildAction.GetKey(), {}, {}, EStatus::Canceled});
			CompletionEvent->Trigger();
		});
		return true;
	}
	return false;
}

bool FRemoteBuildExecutionRequest::IsResultOk(const UE::Zen::FZenHttpRequest::Result& Result, const TCHAR* OperationDesc)
{
	if (Result == Zen::FZenHttpRequest::Result::Failed)
	{
		UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning, "Remote execution system error: operation '%ls' produced a failed result!", OperationDesc);

		State.Owner.End(this, [this]
		{
			CompletionCallback({State.BuildAction.GetKey(), {}, {}, EStatus::Error});
			CompletionEvent->Trigger();
		});
		return false;
	}
	return true;
}

bool FRemoteBuildExecutionRequest::IsResponseOk(const int ResponseCode, const TCHAR* OperationDesc)
{
	if (!UE::Zen::IsSuccessCode(ResponseCode))
	{
		UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning, "Remote execution system error: operation '%ls' produced an error result (%d)!", OperationDesc, ResponseCode);

		State.Owner.End(this, [this]
			{
				CompletionCallback({ State.BuildAction.GetKey(), {}, {}, EStatus::Error });
				CompletionEvent->Trigger();
			});
		return false;
	}
	return true;
}

void FRemoteBuildExecutionRequest::DetermineIfWorkerExists_Async()
{
	LastStage.store((uint8)DDCRemoteExecTrace::EStage::WorkerCheck, std::memory_order_relaxed);

	UE::Tasks::Launch(TEXT("FRemoteBuildExecutionRequest::GetWorkerExists"), [this]
		{
			State.WorkerDescriptor = BuildWorkerDescriptor(State.BuildWorker, Executor.GlobalExecutionTimeoutSeconds);
			State.WorkerDescriptionId = State.WorkerDescriptor.GetHash();

			// Optional payload-channel emission: the worker descriptor bytes. Useful for
			// offline analysis to inspect what worker config produced a given hash.
			if (UE_TRACE_CHANNELEXPR_IS_ENABLED(DDCRemoteExecPayloadChannel))
			{
				FMemoryView View;
				State.WorkerDescriptor.TryGetView(View);
				UE_TRACE_LOG(DDCRemoteExec, WorkerDescriptorPayload, DDCRemoteExecPayloadChannel)
					<< WorkerDescriptorPayload.RequestId(RequestId)
					<< WorkerDescriptorPayload.WorkerHash(reinterpret_cast<const uint8*>(State.WorkerDescriptionId.GetBytes()), uint32(sizeof(FIoHash::ByteArray)))
					<< WorkerDescriptorPayload.Bytes(reinterpret_cast<const uint8*>(View.GetData()), uint32(View.GetSize()));
			}

			TStringBuilder<128> WorkerUri;
			WorkerUri.Append("/compute/workers/");
			WorkerUri << State.WorkerDescriptionId;

			UE::Zen::FZenScopedRequestPtr Request(Executor.RequestPool.Get(), false);
			State.Result = Request->PerformBlockingDownload(WorkerUri, nullptr, Zen::EContentType::CbObject);
			State.ResponseCode = Request->GetResponseCode();

			UE_TRACE_LOG(DDCRemoteExec, WorkerCheck, DDCRemoteExecChannel)
				<< WorkerCheck.RequestId(RequestId)
				<< WorkerCheck.WorkerHash(reinterpret_cast<const uint8*>(State.WorkerDescriptionId.GetBytes()), uint32(sizeof(FIoHash::ByteArray)))
				<< WorkerCheck.HttpStatus(State.ResponseCode)
				<< WorkerCheck.Existed(UE::Zen::IsSuccessCode(State.ResponseCode) ? 1 : 0);

			OnWorkerExistsDetermined(State.Result);
		}
	);
}

void FRemoteBuildExecutionRequest::PostWorkerObject_Async()
{
	LastStage.store((uint8)DDCRemoteExecTrace::EStage::WorkerObjectUpload, std::memory_order_relaxed);

	UE::Tasks::Launch(TEXT("FRemoteBuildExecutionRequest::PostWorkerObject"), [this]
		{
			TStringBuilder<128> WorkerUri;
			WorkerUri.Append("/compute/workers/");
			WorkerUri << State.WorkerDescriptionId;

			Executor.Stats.TotalWorkerObjectsUploaded.AddBlob(State.WorkerDescriptor.GetSize());

			State.NeedHashes.Empty();

			UE::Zen::FZenScopedRequestPtr Request(Executor.RequestPool.Get(), false);
			State.Result = Request->PerformBlockingPost(WorkerUri, State.WorkerDescriptor);
			State.ResponseCode = Request->GetResponseCode();

			if (Request->GetResponseCode() == 404)
			{
				FCbObjectView Response = Request->GetResponseAsObject();
				FCbArrayView NeedArray = Response["need"].AsArrayView();

				for (auto& It : NeedArray)
				{
					State.NeedHashes.Add(It.AsHash());
				}
			}

			UE_TRACE_LOG(DDCRemoteExec, WorkerObjectUpload, DDCRemoteExecChannel)
				<< WorkerObjectUpload.RequestId(RequestId)
				<< WorkerObjectUpload.WorkerHash(reinterpret_cast<const uint8*>(State.WorkerDescriptionId.GetBytes()), uint32(sizeof(FIoHash::ByteArray)))
				<< WorkerObjectUpload.ObjectBytes(uint32(State.WorkerDescriptor.GetSize()))
				<< WorkerObjectUpload.NeedCount(uint32(State.NeedHashes.Num()))
				<< WorkerObjectUpload.HttpStatus(State.ResponseCode);

			OnPostWorkerObjectComplete(State.Result);
		}
	);
}

void FRemoteBuildExecutionRequest::PostWorkerPackage_Async()
{
	LastStage.store((uint8)DDCRemoteExecTrace::EStage::WorkerPackageUpload, std::memory_order_relaxed);

	UE::Tasks::Launch(TEXT("FRemoteBuildExecutionRequest::PostWorkerPackage"), [this]
		{
			TStringBuilder<128> WorkerUri;
			WorkerUri.Append("/compute/workers/");
			WorkerUri << State.WorkerDescriptionId;

			uint64 AttachmentBytes{};
			FCbPackage Package;

			{
				TSet<FIoHash> WorkerFileHashes;
				const TSet<FIoHash>& NeedHashes = State.NeedHashes;
				State.BuildWorker.IterateExecutables([&NeedHashes, &WorkerFileHashes](FUtf8StringView Path, const FIoHash& RawHash, uint64 RawSize)
					{
						if (NeedHashes.Contains(RawHash))
						{
							WorkerFileHashes.Emplace(RawHash);
						}
					});

				State.BuildWorker.IterateFiles([&NeedHashes, &WorkerFileHashes](FUtf8StringView Path, const FIoHash& RawHash, uint64 RawSize)
					{
						if (NeedHashes.Contains(RawHash))
						{
							WorkerFileHashes.Emplace(RawHash);
						}
					});

				if (State.NeedHashes.Num() != WorkerFileHashes.Num())
				{
					UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning, "Remote execution system error: build input file missing!");
					State.Result = UE::Zen::FZenHttpRequest::Result::Failed;
					State.ResponseCode = 0;
					OnPostWorkerPackageComplete(State.Result);
					return;
				}

				FRequestOwner BlockingOwner(EPriority::Blocking);
				State.BuildWorker.Resolve(WorkerFileHashes.Array(), BlockingOwner, [&Package, &AttachmentBytes](FBuildWorkerResolvedParams&& Params)
					{
						for (const FCompressedBuffer& Buffer : Params.Files)
						{
							Package.AddAttachment(FCbAttachment{ Buffer });
							AttachmentBytes += Buffer.GetCompressedSize();
						}
					});
				BlockingOwner.Wait();
			}

			Package.SetObject(State.WorkerDescriptor);

			Executor.Stats.TotalWorkerPackagesUploaded.AddBlob(AttachmentBytes + State.WorkerDescriptor.GetSize());

			UE::Zen::FZenScopedRequestPtr Request(Executor.RequestPool.Get(), false);
			State.Result = Request->PerformBlockingPostPackage(WorkerUri, Package);
			State.ResponseCode = Request->GetResponseCode();

			UE_TRACE_LOG(DDCRemoteExec, WorkerPackageUpload, DDCRemoteExecChannel)
				<< WorkerPackageUpload.RequestId(RequestId)
				<< WorkerPackageUpload.WorkerHash(reinterpret_cast<const uint8*>(State.WorkerDescriptionId.GetBytes()), uint32(sizeof(FIoHash::ByteArray)))
				<< WorkerPackageUpload.FilesUploaded(uint32(Package.GetAttachments().Num()))
				<< WorkerPackageUpload.BytesUploaded(uint64(AttachmentBytes))
				<< WorkerPackageUpload.HttpStatus(State.ResponseCode);

			OnPostWorkerPackageComplete(State.Result);
		}
	);
}

void FRemoteBuildExecutionRequest::PrepareActionForPost()
{
	if (!State.Action)
	{
		FCbWriter BuildActionWriter;
		State.BuildAction.Save(BuildActionWriter);
		State.Action = BuildActionWriter.Save().AsObject();
		State.ActionId = State.Action.GetHash();

		// Emit the action descriptor bytes once, when first constructed. The payload channel
		// is off by default; opt in via -trace=DDCRemoteExecPayloadChannel to capture this.
		if (UE_TRACE_CHANNELEXPR_IS_ENABLED(DDCRemoteExecPayloadChannel))
		{
			FMemoryView View;
			State.Action.TryGetView(View);
			UE_TRACE_LOG(DDCRemoteExec, ActionDescriptorPayload, DDCRemoteExecPayloadChannel)
				<< ActionDescriptorPayload.RequestId(RequestId)
				<< ActionDescriptorPayload.ActionHash(reinterpret_cast<const uint8*>(State.ActionId.GetBytes()), uint32(sizeof(FIoHash::ByteArray)))
				<< ActionDescriptorPayload.Bytes(reinterpret_cast<const uint8*>(View.GetData()), uint32(View.GetSize()));
		}
	}
}

void FRemoteBuildExecutionRequest::PostActionObject_Async()
{
	UE::Tasks::Launch(TEXT("FRemoteBuildExecutionRequest::PostActionObject"), [this]
		{
			PrepareActionForPost();

			TStringBuilder<128> ActionUri;
			ActionUri.Append("/compute/jobs/");
			ActionUri << State.WorkerDescriptionId;
			ActionUri << "?priority=" << (uint8)State.Owner.GetPriority();

			State.NeedHashes.Empty();

			Executor.Stats.TotalActionObjectsUploaded.AddBlob(State.Action.GetSize());

			UE::Zen::FZenScopedRequestPtr Request(Executor.RequestPool.Get(), false);
			State.Result = Request->PerformBlockingPost(ActionUri, State.Action);
			State.ResponseCode = Request->GetResponseCode();

			if (Request->GetResponseCode() == 404)
			{
				FCbObjectView Response = Request->GetResponseAsObject();
				FCbArrayView NeedArray = Response["need"].AsArrayView();

				for (auto& It : NeedArray)
				{
					State.NeedHashes.Add(It.AsHash());
				}
			}

			UE_TRACE_LOG(DDCRemoteExec, ActionSubmit, DDCRemoteExecChannel)
				<< ActionSubmit.RequestId(RequestId)
				<< ActionSubmit.ActionHash(reinterpret_cast<const uint8*>(State.ActionId.GetBytes()), uint32(sizeof(FIoHash::ByteArray)))
				<< ActionSubmit.PackageBytes(uint64(State.Action.GetSize()))
				<< ActionSubmit.AttachmentCount(0)
				<< ActionSubmit.HttpStatus(State.ResponseCode)
				<< ActionSubmit.Lsn(-1);

			OnPostActionObjectComplete(State.Result);
		}
	);
}

void FRemoteBuildExecutionRequest::PostActionPackage_Async()
{
	UE::Tasks::Launch(TEXT("FRemoteBuildExecutionRequest::PostActionPackage"), [this]
		{
			PrepareActionForPost();

			uint64 AttachmentBytes{};
			FCbPackage ActionPackage;

			// It's valid for NeedHashes to be empty, in the case we go ahead and skip
			// the initial "needs" probe because the inputs are very small so we may
			// as well go ahead and send all of them at once without prior negotiation.

			const TSet<FIoHash>& NeedHashes = State.NeedHashes;
			State.BuildInputs.Get().IterateInputs([&NeedHashes, &ActionPackage, &AttachmentBytes](FUtf8StringView Key, const FCompressedBuffer& Buffer)
				{
					if (NeedHashes.IsEmpty() || NeedHashes.Contains(Buffer.GetRawHash()))
					{
						ActionPackage.AddAttachment(FCbAttachment{ Buffer });
						AttachmentBytes += Buffer.GetCompressedSize();
					}
				});

			if (!State.NeedHashes.IsEmpty() && (State.NeedHashes.Num() != ActionPackage.GetAttachments().Num()))
			{
				UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning, "Remote execution system error: build input attachment missing!");
				State.Result = UE::Zen::FZenHttpRequest::Result::Failed;
				State.ResponseCode = 0;
				OnPostActionPackageComplete(State.Result);
				return;
			}

			ActionPackage.SetObject(State.Action);

			TStringBuilder<128> ActionUri;
			ActionUri.Append("/compute/jobs/");
			ActionUri << State.WorkerDescriptionId;
			ActionUri << "?priority=" << (uint8)State.Owner.GetPriority();

			Executor.Stats.TotalActionPackagesUploaded.AddBlob(AttachmentBytes + State.Action.GetSize());

			UE::Zen::FZenScopedRequestPtr Request(Executor.RequestPool.Get(), false);
			State.Result = Request->PerformBlockingPostPackage(ActionUri, ActionPackage);
			State.ResponseCode = Request->GetResponseCode();

			UE_TRACE_LOG(DDCRemoteExec, ActionSubmit, DDCRemoteExecChannel)
				<< ActionSubmit.RequestId(RequestId)
				<< ActionSubmit.ActionHash(reinterpret_cast<const uint8*>(State.ActionId.GetBytes()), uint32(sizeof(FIoHash::ByteArray)))
				<< ActionSubmit.PackageBytes(uint64(AttachmentBytes + State.Action.GetSize()))
				<< ActionSubmit.AttachmentCount(uint32(ActionPackage.GetAttachments().Num()))
				<< ActionSubmit.HttpStatus(State.ResponseCode)
				<< ActionSubmit.Lsn(-1);

			OnPostActionPackageComplete(State.Result);
		}
	);
}

void FRemoteBuildExecutionRequest::GetResultPackage_Async()
{
	UE::Tasks::Launch(TEXT("FRemoteBuildExecutionRequest::GetResultPackage"), [this]
		{
			TStringBuilder<128> JobGetUri;
			JobGetUri.Append("/compute/jobs/");
			JobGetUri << State.WorkerDescriptionId;
			JobGetUri << "/";
			JobGetUri << State.ActionId;

			UE::Zen::FZenScopedRequestPtr Request(Executor.RequestPool.Get(), false);
			State.Result = Request->PerformBlockingDownload(JobGetUri.ToString(), nullptr, UE::Zen::EContentType::CbPackage);
			State.ResponseCode = Request->GetResponseCode();
			if (State.ResponseCode == 200)
			{
				Executor.Stats.TotalPackagesDownloaded.AddBlob(Request->GetResponseBuffer().Num());
				State.ResultPackage = Request->GetResponseAsPackage();
			}
			else if (State.ResponseCode == 404)
			{
				const uint64 NewTimedOut = Executor.Stats.TotalTimedOutRemoteBuilds.fetch_add(1, std::memory_order_relaxed) + 1;
				TRACE_INT_VALUE(TEXT("DDCRemoteExec::TotalTimedOut"), int64(NewTimedOut));

				UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning, "result package missing (uri: %ls)", *JobGetUri);
			}
			
			OnGetResultPackageComplete(State.Result);
		}
	);
}

void FRemoteBuildExecutionRequest::QueueGetResultPackage()
{
	LastStage.store((uint8)DDCRemoteExecTrace::EStage::ResultWait, std::memory_order_relaxed);

	auto Callback = [this](const bool Continue) mutable
	{
		if (!Continue)
		{
			FinalStatus = (uint8)DDCRemoteExecTrace::EFinalStatus::Cancel;
			State.Owner.End(this, [this]
				{
					CompletionCallback({ State.BuildAction.GetKey(), {}, {}, EStatus::Canceled });
					CompletionEvent->Trigger();
				});
			return;
		}
		GetResultPackage_Async();
	};

	Executor.AddResultWaitRequest(MoveTemp(Callback));
}

void FRemoteBuildExecutionRequest::OnWorkerExistsDetermined(const UE::Zen::FZenHttpRequest::Result& Result)
{
	if (ProcessCancellation())
	{
		return;
	}

	if (!IsResultOk(Result, TEXT("GetWorkerExists")))
	{
		return;
	}

	if (State.ResponseCode == 404)
	{
		// Worker missing, proceed to posting Object
		PostWorkerObject_Async();
		return;
	}

	if (!IsResponseOk(State.ResponseCode, TEXT("GetWorkerExists")))
	{
		return;
	}

	// Worker exists, proceed to action
	BeginActionSubmission();
}

void FRemoteBuildExecutionRequest::OnPostWorkerObjectComplete(const UE::Zen::FZenHttpRequest::Result& Result)
{
	if (ProcessCancellation())
	{
		return;
	}

	if (!IsResultOk(Result, TEXT("PostWorkerObject")))
	{
		return;
	}

	if (State.ResponseCode == 404)
	{
		// Worker content missing, proceed to posting Package
		PostWorkerPackage_Async();
		return;
	}

	if (!IsResponseOk(State.ResponseCode, TEXT("PostWorkerObject")))
	{
		return;
	}

	// Worker exists and is not missing anything, proceed to action
	BeginActionSubmission();
}
void FRemoteBuildExecutionRequest::OnPostWorkerPackageComplete(const UE::Zen::FZenHttpRequest::Result& Result)
{
	if (ProcessCancellation())
	{
		return;
	}

	if (!IsResultOk(Result, TEXT("PostWorkerPackage")) || !IsResponseOk(State.ResponseCode, TEXT("PostWorkerPackage")))
	{
		return;
	}

	// Worker exists and is not missing anything, proceed to action
	BeginActionSubmission();
}

void FRemoteBuildExecutionRequest::OnPostActionObjectComplete(const UE::Zen::FZenHttpRequest::Result& Result)
{
	if (ProcessCancellation())
	{
		return;
	}

	if (!IsResultOk(Result, TEXT("PostActionObject")))
	{
		return;
	}

	if (State.ResponseCode == 404)
	{
		// Action content missing, proceed to posting Package
		PostActionPackage_Async();
		return;
	}

	if (!IsResponseOk(State.ResponseCode, TEXT("PostActionObject")))
	{
		return;
	}

	// Action posted, proceed to waiting
	QueueGetResultPackage();
}

void FRemoteBuildExecutionRequest::OnPostActionPackageComplete(const UE::Zen::FZenHttpRequest::Result& Result)
{
	if (ProcessCancellation())
	{
		return;
	}

	if (!IsResultOk(Result, TEXT("PostActionPackage")) || !IsResponseOk(State.ResponseCode, TEXT("PostActionPackage")))
	{
		return;
	}

	// Action posted, proceed to waiting
	QueueGetResultPackage();
}

void FRemoteBuildExecutionRequest::OnGetResultPackageComplete(const UE::Zen::FZenHttpRequest::Result& Result)
{
	if (ProcessCancellation())
	{
		return;
	}

	if (!IsResultOk(Result, TEXT("GetResultPackage")))
	{
		return;
	}

	if (State.ResponseCode == 202 /* Accepted */)
	{
		// Result is not yet available but the job is pending/running
		QueueGetResultPackage();
		return;
	}

	if (!IsResponseOk(State.ResponseCode, TEXT("GetResultPackage")))
	{
		return;
	}

	// Compute attachment summary before DeliverBuildOutput consumes the package state.
	uint32 AttachmentCount = 0;
	uint64 AttachmentTotalBytes = 0;
	for (const FCbAttachment& Att : State.ResultPackage.GetAttachments())
	{
		++AttachmentCount;
		AttachmentTotalBytes += Att.AsCompressedBinary().GetCompressedSize();
	}

	UE_TRACE_LOG(DDCRemoteExec, ResultReceived, DDCRemoteExecChannel)
		<< ResultReceived.RequestId(RequestId)
		<< ResultReceived.MainObjectBytes(uint32(State.ResultPackage.GetObject().GetSize()))
		<< ResultReceived.AttachmentCount(AttachmentCount)
		<< ResultReceived.AttachmentTotalBytes(AttachmentTotalBytes)
		<< ResultReceived.HttpStatus(State.ResponseCode);

	if (UE_TRACE_CHANNELEXPR_IS_ENABLED(DDCRemoteExecPayloadChannel))
	{
		FMemoryView View;
		State.ResultPackage.GetObject().TryGetView(View);
		UE_TRACE_LOG(DDCRemoteExec, ResultPayload, DDCRemoteExecPayloadChannel)
			<< ResultPayload.RequestId(RequestId)
			<< ResultPayload.Bytes(reinterpret_cast<const uint8*>(View.GetData()), uint32(View.GetSize()))
			<< ResultPayload.AttachmentCount(AttachmentCount)
			<< ResultPayload.AttachmentTotalBytes(AttachmentTotalBytes);
	}

	DeliverBuildOutput();
}

void FRemoteBuildExecutionRequest::DeliverBuildOutput()
{
	FOptionalBuildOutput RemoteBuildOutput = FBuildOutput::Load(State.BuildAction.GetName(), State.BuildAction.GetFunction(), State.ResultPackage.GetObject());

	if (RemoteBuildOutput.IsNull())
	{
		UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning, "Remote execution system error: build output blob missing!");
		State.Owner.End(this, [this]
			{
				CompletionCallback({ State.BuildAction.GetKey(), {}, {}, EStatus::Error });
				CompletionEvent->Trigger();
			});
		return;
	}

	FBuildOutputBuilder OutputBuilder = State.BuildSystem.CreateOutput(State.BuildAction.GetName(), State.BuildAction.GetFunction());

	for (const FBuildOutputMessage& Message : RemoteBuildOutput.Get().GetMessages())
	{
		OutputBuilder.AddMessage(Message);
	}

	for (const FBuildOutputLog& Log : RemoteBuildOutput.Get().GetLogs())
	{
		OutputBuilder.AddLog(Log);
	}

	for (const FValueWithId& Value : RemoteBuildOutput.Get().GetValues())
	{
		FCompressedBuffer BufferForValue;

		if (const FCbAttachment* Attachment = State.ResultPackage.FindAttachment(Value.GetRawHash()))
		{
			BufferForValue = Attachment->AsCompressedBinary();
		}

		if (BufferForValue.IsNull())
		{
			UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning, "Remote execution system error: payload blob missing!");
			State.Owner.End(this, [this]
				{
					CompletionCallback({ State.BuildAction.GetKey(), {}, {}, EStatus::Error });
					CompletionEvent->Trigger();
				});
			return;
		}

		OutputBuilder.AddValue(Value.GetId(), FValue(MoveTemp(BufferForValue)));
	}

	FBuildOutput BuildOutput = OutputBuilder.Build();

	const uint64 NewSuccessful = Executor.Stats.TotalSuccessfulRemoteBuilds.fetch_add(1, std::memory_order_relaxed) + 1;
	TRACE_INT_VALUE(TEXT("DDCRemoteExec::TotalSuccessful"), int64(NewSuccessful));

	FinalStatus = (uint8)DDCRemoteExecTrace::EFinalStatus::Ok;
	State.Owner.End(this, [this, &BuildOutput]() mutable
		{
			CompletionCallback({ State.BuildAction.GetKey(), MoveTemp(BuildOutput), {}, EStatus::Ok });
			CompletionEvent->Trigger();
		});
}

void FRemoteBuildExecutionRequest::DeliverError(const TCHAR* Reason)
{
	UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning, "Remote execution system error: %ls", Reason);

	const uint64 NewErrored = Executor.Stats.TotalErroredRemoteBuilds.fetch_add(1, std::memory_order_relaxed) + 1;
	TRACE_INT_VALUE(TEXT("DDCRemoteExec::TotalErrored"), int64(NewErrored));

	State.Owner.End(this, [this]
		{
			CompletionCallback({ State.BuildAction.GetKey(), {}, {}, EStatus::Error });
			CompletionEvent->Trigger();
		});
}

void FRemoteBuildExecutionRequest::DeliverCancel()
{
	UE_TRACE_LOG(DDCRemoteExec, RequestCancel, DDCRemoteExecChannel)
		<< RequestCancel.RequestId(RequestId)
		<< RequestCancel.Stage(LastStage.load(std::memory_order_relaxed));

	const uint64 NewCancelled = Executor.Stats.TotalCancelledRemoteBuilds.fetch_add(1, std::memory_order_relaxed) + 1;
	TRACE_INT_VALUE(TEXT("DDCRemoteExec::TotalCancelled"), int64(NewCancelled));

	FinalStatus = (uint8)DDCRemoteExecTrace::EFinalStatus::Cancel;
	State.Owner.End(this, [this]
		{
			CompletionCallback({ State.BuildAction.GetKey(), {}, {}, EStatus::Canceled });
			CompletionEvent->Trigger();
		});
}

void FRemoteBuildExecutionRequest::OnQueueResultReceived(FCbPackage&& Package)
{
	// Polling thread context. The LSN map entry has already been removed by the caller.
	QueueLsn = -1;

	if (bCancelPending.load(std::memory_order_relaxed))
	{
		DeliverCancel();
		return;
	}

	State.ResultPackage = MoveTemp(Package);

	uint32 AttachmentCount = 0;
	uint64 AttachmentTotalBytes = 0;
	for (const FCbAttachment& Att : State.ResultPackage.GetAttachments())
	{
		++AttachmentCount;
		AttachmentTotalBytes += Att.AsCompressedBinary().GetCompressedSize();
	}

	UE_TRACE_LOG(DDCRemoteExec, ResultReceived, DDCRemoteExecChannel)
		<< ResultReceived.RequestId(RequestId)
		<< ResultReceived.MainObjectBytes(uint32(State.ResultPackage.GetObject().GetSize()))
		<< ResultReceived.AttachmentCount(AttachmentCount)
		<< ResultReceived.AttachmentTotalBytes(AttachmentTotalBytes)
		<< ResultReceived.HttpStatus(200);

	if (UE_TRACE_CHANNELEXPR_IS_ENABLED(DDCRemoteExecPayloadChannel))
	{
		FMemoryView View;
		State.ResultPackage.GetObject().TryGetView(View);
		UE_TRACE_LOG(DDCRemoteExec, ResultPayload, DDCRemoteExecPayloadChannel)
			<< ResultPayload.RequestId(RequestId)
			<< ResultPayload.Bytes(reinterpret_cast<const uint8*>(View.GetData()), uint32(View.GetSize()))
			<< ResultPayload.AttachmentCount(AttachmentCount)
			<< ResultPayload.AttachmentTotalBytes(AttachmentTotalBytes);
	}

	DeliverBuildOutput();
}

// Branch point invoked from the three "worker upload finished" paths. Routes either to the
// legacy per-action endpoints or to the new queue-API submission path based on the flag
// captured at request construction time.
void FRemoteBuildExecutionRequest::BeginActionSubmission()
{
	LastStage.store((uint8)DDCRemoteExecTrace::EStage::ActionSubmit, std::memory_order_relaxed);

	if (bUseQueueApi)
	{
		SubmitActionToQueue_Async();
		return;
	}

	if (Executor.IsContentNegotiationEnabled())
	{
		PostActionObject_Async();
	}
	else
	{
		// Skip the content negotiation and just post the action if
		// the inputs are small enough or if we just know that it's
		// very unlikely that the remote end has the content.
		PostActionPackage_Async();
	}
}

// Build the action package with all input attachments. Used by the queue-API submission path
// where we always send the full package (no content-negotiation round-trip).
FCbPackage FRemoteBuildExecutionRequest::BuildActionPackage()
{
	PrepareActionForPost();

	FCbPackage Package;
	uint64 AttachmentBytes{};

	if (!State.BuildInputs.IsNull())
	{
		State.BuildInputs.Get().IterateInputs([&Package, &AttachmentBytes](FUtf8StringView Key, const FCompressedBuffer& Buffer)
			{
				Package.AddAttachment(FCbAttachment{ Buffer });
				AttachmentBytes += Buffer.GetCompressedSize();
			});
	}

	Package.SetObject(State.Action);

	Executor.Stats.TotalActionPackagesUploaded.AddBlob(AttachmentBytes + State.Action.GetSize());

	return Package;
}

void FRemoteBuildExecutionRequest::SubmitActionToQueue_Async()
{
	UE::Tasks::Launch(TEXT("FRemoteBuildExecutionRequest::SubmitActionToQueue"), [this]
		{
			if (ProcessCancellation())
			{
				return;
			}

			FCbPackage ActionPackage = BuildActionPackage();
			const uint64 PackageBytes = ActionPackage.GetObject().GetSize();
			const int32 AttachmentCount = ActionPackage.GetAttachments().Num();
			uint64 AttachmentBytesTotal = 0;
			for (const FCbAttachment& Att : ActionPackage.GetAttachments())
			{
				AttachmentBytesTotal += Att.AsCompressedBinary().GetCompressedSize();
			}

			int32 Lsn = -1;
			const bool bOk = Executor.QueueClient->SubmitAction(ActionPackage, State.Owner.GetPriority(), Lsn);

			UE_TRACE_LOG(DDCRemoteExec, ActionSubmit, DDCRemoteExecChannel)
				<< ActionSubmit.RequestId(RequestId)
				<< ActionSubmit.ActionHash(reinterpret_cast<const uint8*>(State.ActionId.GetBytes()), uint32(sizeof(FIoHash::ByteArray)))
				<< ActionSubmit.PackageBytes(PackageBytes + AttachmentBytesTotal)
				<< ActionSubmit.AttachmentCount(uint32(AttachmentCount))
				<< ActionSubmit.HttpStatus(bOk ? 200 : 0)
				<< ActionSubmit.Lsn(Lsn);

			if (!bOk)
			{
				const uint64 NewSubmitFailures = Executor.Stats.TotalSubmitFailures.fetch_add(1, std::memory_order_relaxed) + 1;
				TRACE_INT_VALUE(TEXT("DDCRemoteExec::TotalSubmitFailures"), int64(NewSubmitFailures));
				DeliverError(TEXT("queue submit failed"));
				return;
			}

			// Order matters: write all per-request state BEFORE publishing `this` to the
			// in-flight map. Once RegisterInFlight returns, the polling thread can find this
			// request, observe bCancelPending or expiry, and destroy it via DeliverCancel /
			// DeliverError. Any access to members after RegisterInFlight is a UAF.
			QueueLsn = Lsn;
			SubmissionCycles = FPlatformTime::Cycles64();
			LastStage.store((uint8)DDCRemoteExecTrace::EStage::ResultWait, std::memory_order_relaxed);
			Executor.RegisterInFlight(Lsn, this);

			// From here, the executor's polling thread owns delivery of the result. If we are
			// cancelled before completion, the polling thread's cancellation sweep observes
			// bCancelPending, removes us from the map, and calls DeliverCancel. If the request
			// exceeds the per-request deadline, the timeout sweep does the same with DeliverError.
		}
	);
}

// =====================================================================================
// FZenQueueClient
// =====================================================================================

bool FZenQueueClient::BuildQueueUri(TStringBuilder<128>& OutUri) const
{
	FScopeLock Lock(&TokenLock);
	if (QueueToken.IsEmpty())
	{
		return false;
	}
	OutUri.Reset();
	OutUri.Append(TEXT("/compute/queues/"));
	OutUri.Append(*QueueToken);
	return true;
}

bool FZenQueueClient::EnsureQueue(bool bForce)
{
	{
		FScopeLock Lock(&TokenLock);
		if (!bForce && !QueueToken.IsEmpty())
		{
			return true;
		}
	}

	FCbWriter Body;
	Body.BeginObject();
	if (!IdempotencyKey.IsEmpty())
	{
		Body.AddString(ANSITEXTVIEW("idempotency_key"), *IdempotencyKey);
	}
	{
		FString Hostname = FPlatformProcess::ComputerName();
		if (!Hostname.IsEmpty())
		{
			Body.AddString(ANSITEXTVIEW("hostname"), *Hostname);
		}
	}
	Body.EndObject();
	FCbObject BodyObject = Body.Save().AsObject();

	UE::Zen::FZenScopedRequestPtr Request(&Pool, false);
	UE::Zen::FZenHttpRequest::Result Result = Request->PerformBlockingPost(
		TEXTVIEW("/compute/queues/remote"), BodyObject, UE::Zen::EContentType::CbObject);

	if (Result != UE::Zen::FZenHttpRequest::Result::Success)
	{
		UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning,
			"Queue create failed: transport error (curl=%d)", Request->GetErrorCode());
		return false;
	}

	const int ResponseCode = Request->GetResponseCode();
	if (!UE::Zen::IsSuccessCode(ResponseCode))
	{
		UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning,
			"Queue create failed: HTTP %d", ResponseCode);
		return false;
	}

	FCbObjectView Response = Request->GetResponseAsObject();
	FString NewToken(Response[ANSITEXTVIEW("queue_token")].AsString());
	int32 NewQueueId = (int32)Response[ANSITEXTVIEW("queue_id")].AsInt32();

	if (NewToken.IsEmpty())
	{
		UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning,
			"Queue create returned empty queue_token");
		return false;
	}

	{
		FScopeLock Lock(&TokenLock);
		QueueToken = MoveTemp(NewToken);
		QueueId = NewQueueId;
	}
	return true;
}

bool FZenQueueClient::SubmitAction(const FCbPackage& ActionPackage, EPriority Priority, int32& OutLsn)
{
	OutLsn = -1;

	TStringBuilder<128> Uri;
	if (!BuildQueueUri(Uri))
	{
		UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning,
			"SubmitAction called without an established queue token");
		return false;
	}
	Uri.Append(TEXT("/jobs?priority="));
	Uri.Appendf(TEXT("%u"), (uint8)Priority);

	UE::Zen::FZenScopedRequestPtr Request(&Pool, false);
	UE::Zen::FZenHttpRequest::Result Result = Request->PerformBlockingPostPackage(
		Uri.ToView(), ActionPackage, UE::Zen::EContentType::CbObject);

	if (Result != UE::Zen::FZenHttpRequest::Result::Success)
	{
		UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning,
			"SubmitAction transport failure (curl=%d)", Request->GetErrorCode());
		return false;
	}

	const int ResponseCode = Request->GetResponseCode();
	if (ResponseCode == 404)
	{
		// Either the queue token is no longer valid, or attachments were rejected. The Zen
		// queue API surfaces both with 404; we cannot usefully distinguish without inspecting
		// the body. Invalidate the token so the next operation re-establishes; if the issue
		// was actually a missing attachment, the next submit will fail again with the same
		// shape and we'll log the pattern as repeated submit failures.
		InvalidateQueue();
		UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning,
			"SubmitAction got 404 (queue token invalidated for re-creation)");
		return false;
	}

	if (!UE::Zen::IsSuccessCode(ResponseCode))
	{
		UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning,
			"SubmitAction HTTP %d", ResponseCode);
		return false;
	}

	FCbObjectView Response = Request->GetResponseAsObject();
	FCbFieldView LsnField = Response[ANSITEXTVIEW("lsn")];
	if (!LsnField.IsInteger())
	{
		UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning,
			"SubmitAction response missing 'lsn' field");
		return false;
	}
	OutLsn = (int32)LsnField.AsInt32();
	return true;
}

FZenQueueClient::EPollResult FZenQueueClient::PollCompleted(TArray<int32>& OutCompletedLsns)
{
	OutCompletedLsns.Reset();

	TStringBuilder<128> Uri;
	if (!BuildQueueUri(Uri))
	{
		return EPollResult::QueueExpired;
	}
	Uri.Append(TEXT("/completed"));

	UE::Zen::FZenScopedRequestPtr Request(&Pool, false);
	UE::Zen::FZenHttpRequest::Result Result = Request->PerformBlockingDownload(
		Uri.ToView(), nullptr, UE::Zen::EContentType::CbObject);

	if (Result != UE::Zen::FZenHttpRequest::Result::Success)
	{
		return EPollResult::TransportFailure;
	}

	const int ResponseCode = Request->GetResponseCode();
	if (ResponseCode == 404)
	{
		InvalidateQueue();
		return EPollResult::QueueExpired;
	}
	if (!UE::Zen::IsSuccessCode(ResponseCode))
	{
		return EPollResult::TransportFailure;
	}

	FCbObjectView Response = Request->GetResponseAsObject();
	FCbArrayView CompletedArray = Response[ANSITEXTVIEW("completed")].AsArrayView();
	for (FCbFieldView Field : CompletedArray)
	{
		if (Field.IsInteger())
		{
			OutCompletedLsns.Add((int32)Field.AsInt32());
		}
	}
	return EPollResult::Ok;
}

bool FZenQueueClient::FetchResult(int32 Lsn, FCbPackage& OutPackage)
{
	TStringBuilder<128> Uri;
	if (!BuildQueueUri(Uri))
	{
		return false;
	}
	Uri.Append(TEXT("/jobs/"));
	Uri.Appendf(TEXT("%d"), Lsn);

	UE::Zen::FZenScopedRequestPtr Request(&Pool, false);
	UE::Zen::FZenHttpRequest::Result Result = Request->PerformBlockingDownload(
		Uri.ToView(), nullptr, UE::Zen::EContentType::CbPackage);

	if (Result != UE::Zen::FZenHttpRequest::Result::Success)
	{
		return false;
	}

	const int ResponseCode = Request->GetResponseCode();
	if (!UE::Zen::IsSuccessCode(ResponseCode))
	{
		// 404 here means the LSN was retired or never existed - completed-poll already told
		// us it was done, so 404 indicates a server-side state desync. Treat as failure.
		UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning,
			"FetchResult HTTP %d for lsn=%d", ResponseCode, Lsn);
		return false;
	}

	OutPackage = Request->GetResponseAsPackage();
	return true;
}

void FZenQueueClient::Drain()
{
	TStringBuilder<128> Uri;
	if (!BuildQueueUri(Uri))
	{
		return;
	}
	Uri.Append(TEXT("/drain"));

	// Best-effort. We deliberately do not check the response; the engine is shutting down and
	// any error here is just orphaned server-side work that the queue's idle expiry will reap.
	UE::Zen::FZenScopedRequestPtr Request(&Pool, false);
	(void)Request->PerformBlockingPost(Uri.ToView(), FMemoryView());
}

// =====================================================================================
// FRemoteBuildWorkerExecutor - queue-mode helpers
// =====================================================================================

void FRemoteBuildWorkerExecutor::RegisterInFlight(int32 Lsn, FRemoteBuildExecutionRequest* Request)
{
	int32 NewDepth;
	{
		FScopeLock Lock(&InFlightLock);
		InFlightByLsn.Add(Lsn, Request);
		NewDepth = InFlightByLsn.Num();
	}
	TRACE_INT_VALUE(TEXT("DDCRemoteExec::QueueDepth"), NewDepth);
}

void FRemoteBuildWorkerExecutor::UnregisterInFlight(int32 Lsn)
{
	int32 NewDepth;
	{
		FScopeLock Lock(&InFlightLock);
		InFlightByLsn.Remove(Lsn);
		NewDepth = InFlightByLsn.Num();
	}
	TRACE_INT_VALUE(TEXT("DDCRemoteExec::QueueDepth"), NewDepth);
}

// One iteration of the queue-mode polling thread body.
//
// Order of operations:
//   1) Cancellation sweep: any in-flight request whose Cancel() has been called gets removed
//      from the map and delivered a cancel callback. We do this BEFORE the completion poll
//      so a request that was cancelled mid-flight doesn't race with a fetched result.
//   1b) Timeout sweep: any request that has been in-flight longer than QueueRequestTimeoutSeconds
//      is failed with DeliverError. This is the safety net for server-side failures that never
//      report an LSN on /completed (worker crashes, build errors), which would otherwise hang
//      forever and keep the queue alive past its idle expiry.
//   2) Poll /completed for the queue. On 404, attempt to recreate the queue and fail all
//      currently in-flight requests (MVP: no automatic resubmit). On transport failure, skip
//      this tick and try again next time.
//   3) For each completed LSN, atomically remove the request from the map, fetch the result
//      package, and invoke OnQueueResultReceived.
void FRemoteBuildWorkerExecutor::TickQueueMode()
{
	check(QueueClient.IsValid());

	// 1) Cancellation sweep.
	{
		TArray<TPair<int32, FRemoteBuildExecutionRequest*>> ToCancel;
		int32 DepthAfterSweep = 0;
		{
			FScopeLock Lock(&InFlightLock);
			for (auto It = InFlightByLsn.CreateIterator(); It; ++It)
			{
				if (It.Value()->bCancelPending.load(std::memory_order_relaxed))
				{
					ToCancel.Emplace(It.Key(), It.Value());
					It.RemoveCurrent();
				}
			}
			DepthAfterSweep = InFlightByLsn.Num();
		}
		if (!ToCancel.IsEmpty())
		{
			TRACE_INT_VALUE(TEXT("DDCRemoteExec::QueueDepth"), DepthAfterSweep);
		}
		for (TPair<int32, FRemoteBuildExecutionRequest*>& Entry : ToCancel)
		{
			Entry.Value->DeliverCancel();
		}
	}

	// 1b) Timeout sweep. Skipped when the deadline is disabled (-1 or 0).
	if (QueueRequestTimeoutSeconds > 0)
	{
		TArray<FRemoteBuildExecutionRequest*> ToTimeout;
		int32 DepthAfterSweep = 0;
		const uint64 NowCycles = FPlatformTime::Cycles64();
		const double TimeoutSecs = (double)QueueRequestTimeoutSeconds;
		{
			FScopeLock Lock(&InFlightLock);
			for (auto It = InFlightByLsn.CreateIterator(); It; ++It)
			{
				const uint64 SubmittedAt = It.Value()->SubmissionCycles;
				if (SubmittedAt != 0 && FPlatformTime::ToSeconds64(NowCycles - SubmittedAt) > TimeoutSecs)
				{
					ToTimeout.Add(It.Value());
					It.RemoveCurrent();
				}
			}
			DepthAfterSweep = InFlightByLsn.Num();
		}
		if (!ToTimeout.IsEmpty())
		{
			const uint64 NewTimeouts = Stats.TotalQueueTimeouts.fetch_add(uint64(ToTimeout.Num()), std::memory_order_relaxed) + ToTimeout.Num();
			TRACE_INT_VALUE(TEXT("DDCRemoteExec::TotalQueueTimeouts"), int64(NewTimeouts));
			TRACE_INT_VALUE(TEXT("DDCRemoteExec::QueueDepth"), DepthAfterSweep);
			UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning,
				"Queue timeout sweep failed %d in-flight request(s) past %ds deadline",
				ToTimeout.Num(), QueueRequestTimeoutSeconds);
			for (FRemoteBuildExecutionRequest* Request : ToTimeout)
			{
				Request->DeliverError(TEXT("queue request exceeded client-side deadline"));
			}
		}
	}

	// 2) Poll for completed LSNs.
	TArray<int32> CompletedLsns;
	const uint64 PollStartCycles = FPlatformTime::Cycles64();
	const FZenQueueClient::EPollResult PollResult = QueueClient->PollCompleted(CompletedLsns);
	const uint64 PollDurationCycles = FPlatformTime::Cycles64() - PollStartCycles;
	const uint64 NewPolls = Stats.TotalCompletedPolls.fetch_add(1, std::memory_order_relaxed) + 1;
	TRACE_INT_VALUE(TEXT("DDCRemoteExec::TotalCompletedPolls"), int64(NewPolls));
	TRACE_INT_VALUE(TEXT("DDCRemoteExec::LastBatchSize"), int64(CompletedLsns.Num()));
	TRACE_FLOAT_VALUE(TEXT("DDCRemoteExec::LastPollLatencyMs"), float(FPlatformTime::ToMilliseconds64(PollDurationCycles)));

	// Emit QueuePollCompleted regardless of result. HttpStatus uses 0 for "transport failed",
	// 404 for "queue expired", and 200 for "ok". The token prefix lets analysts visually
	// group polls of the same queue across queue-expiry recreations.
	{
		uint8 TokenPrefix[8];
		QueueClient->CopyQueueTokenPrefix(TokenPrefix);
		const int32 EventHttpStatus =
			(PollResult == FZenQueueClient::EPollResult::QueueExpired) ? 404 :
			(PollResult == FZenQueueClient::EPollResult::TransportFailure) ? 0 : 200;
		UE_TRACE_LOG(DDCRemoteExec, QueuePollCompleted, DDCRemoteExecChannel)
			<< QueuePollCompleted.TokenPrefix(TokenPrefix, 8)
			<< QueuePollCompleted.CompletedCount(uint32(CompletedLsns.Num()))
			<< QueuePollCompleted.HttpStatus(EventHttpStatus)
			<< QueuePollCompleted.DurationCycles(PollDurationCycles);
	}

	if (PollResult == FZenQueueClient::EPollResult::QueueExpired)
	{
		const uint64 NewExpiries = Stats.TotalQueueExpiries.fetch_add(1, std::memory_order_relaxed) + 1;
		TRACE_INT_VALUE(TEXT("DDCRemoteExec::TotalQueueExpiries"), int64(NewExpiries));
		UE_LOGF(LogDerivedDataBuildRemoteExecutor, Warning,
			"Zen queue expired; failing in-flight requests and recreating queue");

		// Fail all currently in-flight requests. MVP: no automatic resubmission.
		TArray<FRemoteBuildExecutionRequest*> ToFail;
		{
			FScopeLock Lock(&InFlightLock);
			InFlightByLsn.GenerateValueArray(ToFail);
			InFlightByLsn.Empty();
		}
		TRACE_INT_VALUE(TEXT("DDCRemoteExec::QueueDepth"), 0);

		UE_TRACE_LOG(DDCRemoteExec, QueueExpired, DDCRemoteExecChannel)
			<< QueueExpired.InFlightCount(uint32(ToFail.Num()));

		for (FRemoteBuildExecutionRequest* Request : ToFail)
		{
			Request->DeliverError(TEXT("Zen queue expired before result was delivered"));
		}

		// Best-effort recreate so subsequent submissions can proceed. If this fails, the next
		// tick will try again; meanwhile new submissions will fail their SubmitAction calls.
		if (QueueClient->EnsureQueue(/*bForce=*/true))
		{
			const uint64 NewCreates = Stats.TotalQueueCreates.fetch_add(1, std::memory_order_relaxed) + 1;
			TRACE_INT_VALUE(TEXT("DDCRemoteExec::TotalQueueCreates"), int64(NewCreates));
		}
		return;
	}

	if (PollResult == FZenQueueClient::EPollResult::TransportFailure)
	{
		// Transient. Skip this tick; next sleep + retry.
		return;
	}

	if (CompletedLsns.IsEmpty())
	{
		return;
	}

	// 3) Drain completed LSNs.
	int32 LastDepth = -1;
	for (int32 Lsn : CompletedLsns)
	{
		FRemoteBuildExecutionRequest* Request = nullptr;
		{
			FScopeLock Lock(&InFlightLock);
			if (FRemoteBuildExecutionRequest** Found = InFlightByLsn.Find(Lsn))
			{
				Request = *Found;
				InFlightByLsn.Remove(Lsn);
			}
			LastDepth = InFlightByLsn.Num();
		}

		if (Request == nullptr)
		{
			// Server reported an LSN we don't track. Possible causes: the request was already
			// cancelled and removed by the sweep above (and the server-side completion arrived
			// after); or LSN belongs to a previous queue lifetime. Safe to skip.
			continue;
		}

		FCbPackage ResultPackage;
		if (!QueueClient->FetchResult(Lsn, ResultPackage))
		{
			Request->DeliverError(TEXT("queue FetchResult failed after completion"));
			continue;
		}

		const uint64 NewLsnsCompleted = Stats.TotalLsnsCompleted.fetch_add(1, std::memory_order_relaxed) + 1;
		TRACE_INT_VALUE(TEXT("DDCRemoteExec::TotalLsnsCompleted"), int64(NewLsnsCompleted));
		Stats.TotalPackagesDownloaded.AddBlob(ResultPackage.GetObject().GetSize());
		Request->OnQueueResultReceived(MoveTemp(ResultPackage));
	}

	// Emit a single QueueDepth value at the end of the drain - cheaper than emitting once
	// per LSN, and the per-event QueuePollCompleted already carries the batch size.
	if (LastDepth >= 0)
	{
		TRACE_INT_VALUE(TEXT("DDCRemoteExec::QueueDepth"), LastDepth);
	}
}

} // namespace UE::DerivedData

TOptional<UE::DerivedData::FRemoteBuildWorkerExecutor> GRemoteBuildWorkerExecutor;

void InitDerivedDataBuildRemoteExecutor()
{
	if (!GRemoteBuildWorkerExecutor.IsSet())
	{
		GRemoteBuildWorkerExecutor.Emplace();
	}
}

void DumpDerivedDataBuildRemoteExecutorStats()
{
	static bool bHasRun = false;
	if (GRemoteBuildWorkerExecutor.IsSet() && !bHasRun)
	{
		bHasRun = true;
		GRemoteBuildWorkerExecutor->DumpStats();
	}
}
