// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFWireSession.h"

#include "AutomationWorkerMessages.h"
#include "E2E/MTFE2ELog.h"
#include "E2E/MTFWireMessages.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "MessageEndpointBuilder.h"
#include "MTFResolutionPreference.h"

FMTFWireSession::FMTFWireSession()
{
}

FMTFWireSession::~FMTFWireSession()
{
	Stop();
}

void FMTFWireSession::Start(const FGuid& InSessionGuid)
{
	SessionGuid = InSessionGuid;

	// AnyThread dispatch: TickUntilLambda blocks the game thread without pumping tasks.
	Endpoint = FMessageEndpoint::Builder(TEXT("MTF.E2E.Controller"))
		.ReceivingOnAnyThread()
		.Handling<FMTFHandshakeResponse>(this, &FMTFWireSession::HandleHandshakeResponse)
		.Handling<FMTFOpReply>(this, &FMTFWireSession::HandleOpReply)
		.Handling<FMTFWorkerAdvertisement>(this, &FMTFWireSession::HandleWorkerAdvertisement)
		.Handling<FMTFWorkerLivenessPing>(this, &FMTFWireSession::HandleWorkerLivenessPing)
		.Handling<FAutomationWorkerFindWorkersResponse>(this, &FMTFWireSession::HandleFindWorkersResponse)
		.Handling<FMTFWorkerCensusPong>(this, &FMTFWireSession::HandleCensusPong);

	if (!Endpoint.IsValid())
	{
		UE_LOGF(LogMTFE2EProc, Error, "WireSession: FMessageEndpoint::Build returned null (messaging module unavailable?)");
		return;
	}

	Endpoint->Subscribe<FMTFWorkerAdvertisement>();
	Endpoint->Subscribe<FMTFWorkerLivenessPing>();
	Endpoint->Subscribe<FAutomationWorkerFindWorkersResponse>();
	Endpoint->Subscribe<FMTFWorkerCensusPong>();

	UE_LOGF(LogMTFE2EProc, Log, "WireSession started (guid=%ls)", *SessionGuid.ToString(EGuidFormats::Digits));
}

void FMTFWireSession::Stop()
{
	// Move the endpoint out under PendingLock so concurrent DispatchOp/ExecuteHandshake see
	// it null. SafeRelease must run without PendingLock - handlers it drains take that lock.
	TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> ToRelease;
	{
		FScopeLock Lock(&PendingLock);
		ToRelease = MoveTemp(Endpoint);
	}

	const bool bEndpointWasValid = ToRelease.IsValid();
	FMessageEndpoint::SafeRelease(ToRelease);

	// SafeRelease drained handlers; aborting surviving promises now can't race a late SetValue.
	{
		FScopeLock Lock(&PendingLock);

		for (TPair<int32, FPendingOpRecord>& Pair : PendingOps)
		{
			FMTFOpReplyResult Aborted;
			Aborted.bSucceeded = false;
			Aborted.ErrorText = TEXT("WireSession stopped before reply arrived");
			Pair.Value.Promise.SetValue(MoveTemp(Aborted));
		}
		PendingOps.Reset();

		if (HandshakePromise.IsValid())
		{
			HandshakeError = TEXT("WireSession stopped during handshake");
			HandshakePromise->SetValue(false);
			HandshakePromise.Reset();
		}
	}

	// SafeRelease drained the advertisement handler too, so clearing under AdvertisedLock now
	// can't race a late HandleWorkerAdvertisement. Cleared so a future Start/Stop/Start cycle
	// doesn't inherit stale bGameNetConnected bits or listen-addresses from the prior session.
	{
		FScopeLock Lock(&AdvertisedLock);
		AdvertisedWorkers.Reset();
		LastAdvertisementTime.Reset();
		LastLivenessPingTime.Reset();
		WorkerListenAddresses.Reset();
		WorkerGameNetConnected.Reset();
		WorkerConnectErrors.Reset();
		WorkerConfigured.Reset();
		DiscoveredWorkers.Reset();
		WorkerSettled.Reset();
		WorkerCompanionsPending.Reset();
		WorkerSessionEmptied.Reset();
		WorkerContentUnavailable.Reset();
		WorkerMissingContent.Reset();
		WorkerCurrentMapNames.Reset();
		WorkerCurrentGameModePaths.Reset();
	}

	if (bEndpointWasValid)
	{
		UE_LOGF(LogMTFE2EProc, Log, "WireSession stopped");
	}
}

bool FMTFWireSession::ResolveWorker(FName RoleTag, double TimeoutSeconds, FMessageAddress& OutAddress)
{
	// Peek-then-deadline-then-sleep so TimeoutSeconds=0 returns after one peek and small positive
	// timeouts don't oversleep past the deadline.
	const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
	while (true)
	{
		{
			FScopeLock Lock(&AdvertisedLock);
			if (const FMessageAddress* Found = AdvertisedWorkers.Find(RoleTag))
			{
				OutAddress = *Found;
				return true;
			}
		}

		const double Remaining = Deadline - FPlatformTime::Seconds();
		if (Remaining <= 0.0)
		{
			return false;
		}
		FPlatformProcess::Sleep(static_cast<float>(FMath::Min(0.05, Remaining)));
	}
}

bool FMTFWireSession::HasWorkerAdvertised(FName RoleTag) const
{
	FScopeLock Lock(&AdvertisedLock);
	return LastAdvertisementTime.Contains(RoleTag);
}

double FMTFWireSession::SecondsSinceLastAdvertisement(FName RoleTag) const
{
	FScopeLock Lock(&AdvertisedLock);
	if (const double* Found = LastAdvertisementTime.Find(RoleTag))
	{
		return FPlatformTime::Seconds() - *Found;
	}
	return TNumericLimits<double>::Max();
}

double FMTFWireSession::SecondsSinceLastLivenessSignal(FName RoleTag) const
{
	FScopeLock Lock(&AdvertisedLock);

	const double* AdFound = LastAdvertisementTime.Find(RoleTag);
	const double* PingFound = LastLivenessPingTime.Find(RoleTag);

	if (AdFound == nullptr && PingFound == nullptr)
	{
		return TNumericLimits<double>::Max();
	}

	const double LastSignal = FMath::Max(AdFound != nullptr ? *AdFound : 0.0, PingFound != nullptr ? *PingFound : 0.0);
	return FPlatformTime::Seconds() - LastSignal;
}

bool FMTFWireSession::ExecuteHandshake(const FMessageAddress& Worker, FName RoleTag, const TArray<FMTFHandshakeEntry>& Expected, double SilentTimeoutSeconds, FString& OutError, TFunctionRef<TOptional<FString>()> CheckWorkerDeathReason)
{
	// Local copy keeps endpoint alive across Send if Stop() races.
	TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint;
	TFuture<bool> Future;
	{
		FScopeLock Lock(&PendingLock);
		if (!Endpoint.IsValid())
		{
			OutError = TEXT("Endpoint not running");
			return false;
		}
		LocalEndpoint = Endpoint;
		HandshakePromise = MakeUnique<TPromise<bool>>();
		Future = HandshakePromise->GetFuture();
		HandshakeError.Reset();
		HandshakeWorkerAddr = Worker;
	}

	FMTFHandshakeRequest* Msg = FMessageEndpoint::MakeMessage<FMTFHandshakeRequest>();
	Msg->SessionGuid = SessionGuid;
	Msg->Expected = Expected;

	UE_LOGF(LogMTFE2EProc, Log, "ExecuteHandshake send: worker=%ls role=%ls entries=%d silent-timeout=%.1fs", *Worker.ToString(), *RoleTag.ToString(), Expected.Num(), SilentTimeoutSeconds);
	LocalEndpoint->Send(Msg, Worker);

	// Liveness pings extend the wait for a busy-but-alive worker; the periodic re-send is idempotent and self-heals a lost datagram (unacked UDP).
	constexpr double WaitSliceSeconds = 1.0;
	constexpr double ResendIntervalSeconds = 5.0;
	// A wedged game thread keeps the liveness thread pinging forever; the wall-clock cap keeps init failure bounded.
	constexpr double WallClockCapMultiplier = 5.0;
	const double WaitStartTime = FPlatformTime::Seconds();
	double LastSendTime = WaitStartTime;
	bool bLivenessWaitLogged = false;
	bool bReady = false;
	FString AbandonReason;

	while (true)
	{
		if (Future.WaitFor(FTimespan::FromSeconds(WaitSliceSeconds)))
		{
			bReady = true;
			break;
		}

		if (const TOptional<FString> DeathReason = CheckWorkerDeathReason())
		{
			AbandonReason = FString::Printf(TEXT("Worker process gone: %ls"), **DeathReason);
			UE_LOGF(LogMTFE2EProc, Error, "ExecuteHandshake: worker %ls gone during handshake wait: %ls - abandoning handshake wait", *RoleTag.ToString(), **DeathReason);
			break;
		}

		const double SilentSeconds = SecondsSinceLastLivenessSignal(RoleTag);
		if (SilentSeconds > SilentTimeoutSeconds)
		{
			AbandonReason = FString::Printf(TEXT("Worker silent for %.1fs (limit %.1fs)"), SilentSeconds, SilentTimeoutSeconds);
			UE_LOGF(LogMTFE2EProc, Error, "ExecuteHandshake: worker %ls silent for %.1fs (limit %.1fs) - abandoning handshake wait", *RoleTag.ToString(), SilentSeconds, SilentTimeoutSeconds);
			break;
		}

		const double Now = FPlatformTime::Seconds();
		if ((Now - WaitStartTime) > SilentTimeoutSeconds * WallClockCapMultiplier)
		{
			AbandonReason = FString::Printf(TEXT("Worker alive but unresponsive for %.1fs (cap %.1fs)"), Now - WaitStartTime, SilentTimeoutSeconds * WallClockCapMultiplier);
			UE_LOGF(LogMTFE2EProc, Error, "ExecuteHandshake: worker %ls alive but unresponsive for %.1fs (cap %.1fs) - abandoning handshake wait", *RoleTag.ToString(), Now - WaitStartTime, SilentTimeoutSeconds * WallClockCapMultiplier);
			break;
		}

		if (Now - LastSendTime >= ResendIntervalSeconds)
		{
			LastSendTime = Now;

			FMTFHandshakeRequest* ResendMsg = FMessageEndpoint::MakeMessage<FMTFHandshakeRequest>();
			ResendMsg->SessionGuid = SessionGuid;
			ResendMsg->Expected = Expected;
			LocalEndpoint->Send(ResendMsg, Worker);

			UE_LOGF(LogMTFE2EProc, Log, "ExecuteHandshake: re-sent request to %ls (waited %.1fs)", *RoleTag.ToString(), Now - WaitStartTime);
		}

		if (!bLivenessWaitLogged && (Now - WaitStartTime) > SilentTimeoutSeconds)
		{
			bLivenessWaitLogged = true;
			UE_LOGF(LogMTFE2EProc, Log, "ExecuteHandshake: worker %ls live but no response after %.1fs - holding wait while liveness pings continue", *RoleTag.ToString(), Now - WaitStartTime);
		}
	}

	// Resolve pending promise on timeout to avoid broken-promise assert.
	{
		FScopeLock Lock(&PendingLock);
		if (!bReady && HandshakePromise.IsValid())
		{
			HandshakePromise->SetValue(false);
		}
		HandshakePromise.Reset();
		// An async rejection is more specific than a local abandon reason and wins when present.
		if (!HandshakeError.IsEmpty())
		{
			AbandonReason = HandshakeError;
		}
		HandshakeError.Reset();
	}

	if (!bReady)
	{
		OutError = AbandonReason.IsEmpty() ? TEXT("Handshake timed out") : AbandonReason;
		return false;
	}

	// A resolved-but-rejected future still leaves bReady true; OutError must still carry the rejection detail.
	const bool bAccepted = Future.Get();
	if (!bAccepted && !AbandonReason.IsEmpty())
	{
		OutError = AbandonReason;
	}
	return bAccepted;
}

TFuture<FMTFOpReplyResult> FMTFWireSession::DispatchOp(const FMessageAddress& Worker, FName HandlerClass, FName FunctionName, TArray<uint8> MarshalledArgs)
{
	TPromise<FMTFOpReplyResult> Promise;
	TFuture<FMTFOpReplyResult> Future = Promise.GetFuture();

	TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint;
	int32 CorrelationId = 0;
	{
		FScopeLock Lock(&PendingLock);

		if (const FString* DeadReason = DeadWorkerAddresses.Find(Worker))
		{
			FMTFOpReplyResult Result;
			Result.bSucceeded = false;
			Result.bWorkerConfirmedDead = true;
			Result.ErrorText = *DeadReason;
			Promise.SetValue(MoveTemp(Result));
			return Future;
		}

		if (!Endpoint.IsValid())
		{
			FMTFOpReplyResult Result;
			Result.bSucceeded = false;
			Result.ErrorText = TEXT("WireSession endpoint not running");
			Promise.SetValue(MoveTemp(Result));
			return Future;
		}
		LocalEndpoint = Endpoint;
		CorrelationId = ++CorrelationCounter;

		FPendingOpRecord Record;
		Record.Promise = MoveTemp(Promise);
		Record.Worker = Worker;
		Record.HandlerClass = HandlerClass;
		Record.FunctionName = FunctionName;
		Record.MarshalledArgs = MarshalledArgs;
		Record.LastSendSeconds = FPlatformTime::Seconds();
		PendingOps.Emplace(CorrelationId, MoveTemp(Record));
	}

	FMTFOpDispatch* Msg = FMessageEndpoint::MakeMessage<FMTFOpDispatch>();
	Msg->SessionGuid = SessionGuid;
	Msg->CorrelationId = CorrelationId;
	Msg->HandlerClass = HandlerClass;
	Msg->FunctionName = FunctionName;
	Msg->MarshalledArgs = MoveTemp(MarshalledArgs);

	LocalEndpoint->Send(Msg, Worker);
	return Future;
}

TFuture<FMTFOpReplyResult> FMTFWireSession::DispatchOpByHash(const FMessageAddress& Worker, uint64 OpHash, bool bServerSide, TArray<uint8> MarshalledArgs)
{
	TPromise<FMTFOpReplyResult> Promise;
	TFuture<FMTFOpReplyResult> Future = Promise.GetFuture();

	TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint;
	int32 CorrelationId = 0;
	{
		FScopeLock Lock(&PendingLock);

		if (const FString* DeadReason = DeadWorkerAddresses.Find(Worker))
		{
			FMTFOpReplyResult Result;
			Result.bSucceeded = false;
			Result.bWorkerConfirmedDead = true;
			Result.ErrorText = *DeadReason;
			Promise.SetValue(MoveTemp(Result));
			return Future;
		}

		if (!Endpoint.IsValid())
		{
			FMTFOpReplyResult Result;
			Result.bSucceeded = false;
			Result.ErrorText = TEXT("WireSession endpoint not running");
			Promise.SetValue(MoveTemp(Result));
			return Future;
		}
		LocalEndpoint = Endpoint;
		CorrelationId = ++CorrelationCounter;

		FPendingOpRecord Record;
		Record.Promise = MoveTemp(Promise);
		Record.Worker = Worker;
		Record.bByHash = true;
		Record.OpHash = static_cast<int64>(OpHash);
		Record.bServerSide = bServerSide;
		Record.MarshalledArgs = MarshalledArgs;
		Record.LastSendSeconds = FPlatformTime::Seconds();
		PendingOps.Emplace(CorrelationId, MoveTemp(Record));
	}

	FMTFOpDispatchByHash* Msg = FMessageEndpoint::MakeMessage<FMTFOpDispatchByHash>();
	Msg->SessionGuid = SessionGuid;
	Msg->CorrelationId = CorrelationId;
	Msg->OpHash = static_cast<int64>(OpHash);
	Msg->bServerSide = bServerSide;
	Msg->MarshalledArgs = MoveTemp(MarshalledArgs);

	LocalEndpoint->Send(Msg, Worker);
	return Future;
}

void FMTFWireSession::ResendStalePendingOps()
{
	constexpr double OpResendIntervalSeconds = 5.0;

	struct FResendEntry
	{
		int32 CorrelationId = 0;
		FMessageAddress Worker;
		bool bByHash = false;
		FName HandlerClass;
		FName FunctionName;
		int64 OpHash = 0;
		bool bServerSide = false;
		TArray<uint8> MarshalledArgs;
		int32 ResendCount = 0;
	};

	TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint;
	TArray<FResendEntry> ToResend;
	{
		FScopeLock Lock(&PendingLock);

		if (!Endpoint.IsValid())
		{
			return;
		}
		LocalEndpoint = Endpoint;

		const double Now = FPlatformTime::Seconds();
		for (TPair<int32, FPendingOpRecord>& Pair : PendingOps)
		{
			if (Now - Pair.Value.LastSendSeconds < OpResendIntervalSeconds)
			{
				continue;
			}

			Pair.Value.LastSendSeconds = Now;
			Pair.Value.ResendCount++;

			FResendEntry Entry;
			Entry.CorrelationId = Pair.Key;
			Entry.Worker = Pair.Value.Worker;
			Entry.bByHash = Pair.Value.bByHash;
			Entry.HandlerClass = Pair.Value.HandlerClass;
			Entry.FunctionName = Pair.Value.FunctionName;
			Entry.OpHash = Pair.Value.OpHash;
			Entry.bServerSide = Pair.Value.bServerSide;
			Entry.MarshalledArgs = Pair.Value.MarshalledArgs;
			Entry.ResendCount = Pair.Value.ResendCount;
			ToResend.Add(MoveTemp(Entry));
		}
	}

	for (FResendEntry& Entry : ToResend)
	{
		if (Entry.bByHash)
		{
			FMTFOpDispatchByHash* Msg = FMessageEndpoint::MakeMessage<FMTFOpDispatchByHash>();
			Msg->SessionGuid = SessionGuid;
			Msg->CorrelationId = Entry.CorrelationId;
			Msg->OpHash = Entry.OpHash;
			Msg->bServerSide = Entry.bServerSide;
			Msg->MarshalledArgs = MoveTemp(Entry.MarshalledArgs);
			LocalEndpoint->Send(Msg, Entry.Worker);
		}
		else
		{
			FMTFOpDispatch* Msg = FMessageEndpoint::MakeMessage<FMTFOpDispatch>();
			Msg->SessionGuid = SessionGuid;
			Msg->CorrelationId = Entry.CorrelationId;
			Msg->HandlerClass = Entry.HandlerClass;
			Msg->FunctionName = Entry.FunctionName;
			Msg->MarshalledArgs = MoveTemp(Entry.MarshalledArgs);
			LocalEndpoint->Send(Msg, Entry.Worker);
		}

		UE_LOGF(LogMTFE2EProc, Log, "WireSession: resending unacked op correlation=%d (resend #%d)", Entry.CorrelationId, Entry.ResendCount);
	}
}

void FMTFWireSession::SendShutdown(const FMessageAddress& Worker)
{
	TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint;
	{
		FScopeLock Lock(&PendingLock);
		LocalEndpoint = Endpoint;
	}
	if (!LocalEndpoint.IsValid())
	{
		return;
	}
	FMTFShutdownRequest* Msg = FMessageEndpoint::MakeMessage<FMTFShutdownRequest>();
	Msg->SessionGuid = SessionGuid;
	LocalEndpoint->Send(Msg, Worker);
}

void FMTFWireSession::SendReset(const FMessageAddress& Worker)
{
	TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint;
	{
		FScopeLock Lock(&PendingLock);
		LocalEndpoint = Endpoint;
	}

	if (!LocalEndpoint.IsValid())
	{
		return;
	}

	// Reset clears the worker's op dedup cache; an abandoned pending op left resending past this point would re-execute against the next suite's session.
	AbandonPendingOpsForWorker(Worker, TEXT("Pending op abandoned: worker reset"));

	FMTFWorkerReset* Msg = FMessageEndpoint::MakeMessage<FMTFWorkerReset>();
	Msg->SessionGuid = SessionGuid;

	LocalEndpoint->Send(Msg, Worker);
}

void FMTFWireSession::BroadcastWorkerBootstrap(const FGuid& InSessionGuid, const TArray<FString>& Companions, const TMap<FGuid, FName>& InstanceRoles)
{
	TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint;
	{
		FScopeLock Lock(&PendingLock);
		LocalEndpoint = Endpoint;
	}

	if (!LocalEndpoint.IsValid())
	{
		return;
	}

	FMTFWorkerBootstrap* Msg = FMessageEndpoint::MakeMessage<FMTFWorkerBootstrap>();
	Msg->SessionGuid = InSessionGuid;
	Msg->Companions = Companions;
	Msg->InstanceRoles = InstanceRoles;

	LocalEndpoint->Publish(Msg, EMessageScope::Network);
}

void FMTFWireSession::RequestWorkerCensus(bool bResetDiscovered)
{
	TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint;
	{
		FScopeLock Lock(&PendingLock);
		LocalEndpoint = Endpoint;
	}

	if (!LocalEndpoint.IsValid())
	{
		return;
	}

	if (bResetDiscovered)
	{
		FScopeLock Lock(&AdvertisedLock);
		DiscoveredWorkers.Reset();
	}

	// AutomationWorker only answers FindWorkers when the request carries its discovery-gate changelist.
	static constexpr int32 AutomationDiscoveryChangelist = 10000;

	FAutomationWorkerFindWorkers* Msg = FMessageEndpoint::MakeMessage<FAutomationWorkerFindWorkers>();
	Msg->Changelist = AutomationDiscoveryChangelist;
	Msg->SessionId = SessionGuid;

	LocalEndpoint->Publish(Msg, EMessageScope::Network);

	// FindWorkers alone misses a heavy worker whose AutomationWorker defers its reply until the asset registry finishes loading; the doorbell census answers immediately.
	FMTFWorkerCensusPing* CensusMsg = FMessageEndpoint::MakeMessage<FMTFWorkerCensusPing>();
	CensusMsg->SessionGuid = SessionGuid;

	LocalEndpoint->Publish(CensusMsg, EMessageScope::Network);
}

void FMTFWireSession::HandleFindWorkersResponse(const FAutomationWorkerFindWorkersResponse& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& /*Context*/)
{
	// The controller's own AutomationWorker answers the Network-scope FindWorkers in-process; never census ourselves as a claimable worker.
	if (Msg.SessionId != SessionGuid || Msg.InstanceId == FApp::GetInstanceId())
	{
		return;
	}

	RecordDiscoveredWorker(Msg.InstanceId, NAME_None, /*bDedicatedServer=*/false);
}

void FMTFWireSession::HandleCensusPong(const FMTFWorkerCensusPong& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& /*Context*/)
{
	if (Msg.SessionGuid != SessionGuid || Msg.InstanceId == FApp::GetInstanceId())
	{
		return;
	}

	RecordDiscoveredWorker(Msg.InstanceId, Msg.WokenRoleTag, Msg.bDedicatedServer);
}

void FMTFWireSession::RecordDiscoveredWorker(const FGuid& InstanceId, FName WokenRoleTag, bool bDedicatedServer)
{
	FScopeLock Lock(&AdvertisedLock);

	for (FMTFDiscoveredWorker& Existing : DiscoveredWorkers)
	{
		if (Existing.InstanceId != InstanceId)
		{
			continue;
		}

		if (WokenRoleTag != NAME_None)
		{
			Existing.WokenRoleTag = WokenRoleTag;
		}

		Existing.bDedicatedServer |= bDedicatedServer;
		return;
	}

	FMTFDiscoveredWorker& Added = DiscoveredWorkers.AddDefaulted_GetRef();
	Added.InstanceId = InstanceId;
	Added.WokenRoleTag = WokenRoleTag;
	Added.bDedicatedServer = bDedicatedServer;
}

TArray<FMTFDiscoveredWorker> FMTFWireSession::GetDiscoveredWorkers() const
{
	FScopeLock Lock(&AdvertisedLock);
	return DiscoveredWorkers;
}

void FMTFWireSession::AbandonPendingOpsForWorker(const FMessageAddress& Worker, const FString& Reason)
{
	AbandonPendingOpsForWorkerInternal(Worker, Reason, /*bWorkerConfirmedDead=*/false);
}

void FMTFWireSession::AbandonPendingOpsForWorkerInternal(const FMessageAddress& Worker, const FString& Reason, bool bWorkerConfirmedDead)
{
	TArray<TPromise<FMTFOpReplyResult>> AbandonedPromises;
	{
		FScopeLock Lock(&PendingLock);

		for (TMap<int32, FPendingOpRecord>::TIterator It(PendingOps); It; ++It)
		{
			if (It->Value.Worker == Worker)
			{
				UE_LOGF(LogMTFE2EProc, Log, "WireSession: abandoning pending op correlation=%d: %ls", It->Key, *Reason);
				AbandonedPromises.Add(MoveTemp(It->Value.Promise));
				It.RemoveCurrent();
			}
		}
	}

	for (TPromise<FMTFOpReplyResult>& Promise : AbandonedPromises)
	{
		FMTFOpReplyResult Result;
		Result.bSucceeded = false;
		Result.bWorkerConfirmedDead = bWorkerConfirmedDead;
		Result.ErrorText = Reason;
		Promise.SetValue(MoveTemp(Result));
	}
}

void FMTFWireSession::AbandonPendingOpsForDeadWorker(const FMessageAddress& Worker, const FString& Reason)
{
	{
		FScopeLock Lock(&PendingLock);
		DeadWorkerAddresses.Add(Worker, Reason);
	}

	AbandonPendingOpsForWorkerInternal(Worker, Reason, /*bWorkerConfirmedDead=*/true);
}

void FMTFWireSession::SendDisconnectFromServer(const FMessageAddress& Worker)
{
	TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint;
	{
		FScopeLock Lock(&PendingLock);
		LocalEndpoint = Endpoint;
	}

	if (!LocalEndpoint.IsValid())
	{
		return;
	}

	FMTFDisconnectFromServer* Msg = FMessageEndpoint::MakeMessage<FMTFDisconnectFromServer>();
	Msg->SessionGuid = SessionGuid;

	LocalEndpoint->Send(Msg, Worker);
}

bool FMTFWireSession::TryGetWorkerListenAddress(FName RoleTag, FString& OutAddress) const
{
	FScopeLock Lock(&AdvertisedLock);
	if (const FString* Found = WorkerListenAddresses.Find(RoleTag))
	{
		OutAddress = *Found;
		return !OutAddress.IsEmpty();
	}

	return false;
}

bool FMTFWireSession::IsWorkerGameNetConnected(FName RoleTag) const
{
	FScopeLock Lock(&AdvertisedLock);
	const bool* Found = WorkerGameNetConnected.Find(RoleTag);
	return Found != nullptr && *Found;
}

bool FMTFWireSession::TryGetWorkerConnectError(FName RoleTag, FString& OutError) const
{
	FScopeLock Lock(&AdvertisedLock);
	if (const FString* Found = WorkerConnectErrors.Find(RoleTag))
	{
		OutError = *Found;
		return !OutError.IsEmpty();
	}

	return false;
}

bool FMTFWireSession::IsRoleConfigured(FName RoleTag) const
{
	FScopeLock Lock(&AdvertisedLock);
	const bool* Found = WorkerConfigured.Find(RoleTag);
	return Found != nullptr && *Found;
}

bool FMTFWireSession::IsRoleSettled(FName RoleTag) const
{
	FScopeLock Lock(&AdvertisedLock);
	const bool* Found = WorkerSettled.Find(RoleTag);
	return Found != nullptr && *Found;
}

bool FMTFWireSession::AreRoleCompanionsPending(FName RoleTag) const
{
	FScopeLock Lock(&AdvertisedLock);
	const bool* Found = WorkerCompanionsPending.Find(RoleTag);
	return Found != nullptr && *Found;
}

void FMTFWireSession::ClearAdvertisedWorker(FName RoleTag, const FMessageAddress& KilledAddr)
{
	FScopeLock Lock(&AdvertisedLock);

	AdvertisedWorkers.Remove(RoleTag);
	LastAdvertisementTime.Remove(RoleTag);
	LastLivenessPingTime.Remove(RoleTag);
	WorkerListenAddresses.Remove(RoleTag);
	WorkerGameNetConnected.Remove(RoleTag);
	WorkerConnectErrors.Remove(RoleTag);
	WorkerConfigured.Remove(RoleTag);
	WorkerSettled.Remove(RoleTag);
	WorkerCompanionsPending.Remove(RoleTag);
	WorkerSessionEmptied.Remove(RoleTag);
	WorkerContentUnavailable.Remove(RoleTag);
	WorkerMissingContent.Remove(RoleTag);
	WorkerCurrentMapNames.Remove(RoleTag);
	WorkerCurrentGameModePaths.Remove(RoleTag);

	if (KilledAddr.IsValid())
	{
		RejectedSenders.Add(KilledAddr);
	}
}

void FMTFWireSession::RejectKilledWorker(FName RoleTag, const FMessageAddress& KilledAddr)
{
	FScopeLock Lock(&AdvertisedLock);

	const FMessageAddress* Advertised = AdvertisedWorkers.Find(RoleTag);
	if (Advertised != nullptr && *Advertised == KilledAddr)
	{
		ClearAdvertisedWorker(RoleTag, KilledAddr);
		return;
	}

	if (KilledAddr.IsValid())
	{
		RejectedSenders.Add(KilledAddr);
	}
}

void FMTFWireSession::ClearWorkerGameNetConnected(FName RoleTag)
{
	FScopeLock Lock(&AdvertisedLock);
	WorkerGameNetConnected.Remove(RoleTag);
}

void FMTFWireSession::ClearWorkerConfigured(FName RoleTag)
{
	FScopeLock Lock(&AdvertisedLock);
	WorkerConfigured.Remove(RoleTag);
	WorkerCompanionsPending.Remove(RoleTag);
}

#if !UE_BUILD_SHIPPING
void FMTFWireSession::SetRoleConfiguredForTest(FName RoleTag, bool bConfigured)
{
	FScopeLock Lock(&AdvertisedLock);
	WorkerConfigured.Add(RoleTag, bConfigured);
}

void FMTFWireSession::SetRoleGameNetConnectedForTest(FName RoleTag, bool bConnected)
{
	FScopeLock Lock(&AdvertisedLock);
	WorkerGameNetConnected.Add(RoleTag, bConnected);
}

void FMTFWireSession::MarkRoleAdvertisedForTest(FName RoleTag)
{
	FScopeLock Lock(&AdvertisedLock);
	LastAdvertisementTime.Add(RoleTag, FPlatformTime::Seconds());
}
#endif

void FMTFWireSession::ClearWorkerContentUnavailable(FName RoleTag)
{
	FScopeLock Lock(&AdvertisedLock);
	WorkerContentUnavailable.Remove(RoleTag);
	WorkerMissingContent.Remove(RoleTag);
}

bool FMTFWireSession::IsServerSessionEmptied(FName RoleTag) const
{
	FScopeLock Lock(&AdvertisedLock);

	const bool* Found = WorkerSessionEmptied.Find(RoleTag);
	return Found != nullptr && *Found;
}

bool FMTFWireSession::IsRoleContentUnavailable(FName RoleTag, FString& OutMissing) const
{
	FScopeLock Lock(&AdvertisedLock);

	const bool* Found = WorkerContentUnavailable.Find(RoleTag);
	if (Found == nullptr || !*Found)
	{
		return false;
	}

	if (const FString* FoundMissing = WorkerMissingContent.Find(RoleTag))
	{
		OutMissing = *FoundMissing;
	}

	return true;
}

bool FMTFWireSession::TryGetWorkerCurrentWorld(FName RoleTag, FString& OutMapName, FString& OutGameModePath) const
{
	FScopeLock Lock(&AdvertisedLock);

	const FString* FoundMap = WorkerCurrentMapNames.Find(RoleTag);
	if (FoundMap == nullptr || FoundMap->IsEmpty())
	{
		return false;
	}

	const FString* FoundGameMode = WorkerCurrentGameModePaths.Find(RoleTag);

	OutMapName = *FoundMap;
	OutGameModePath = FoundGameMode != nullptr ? *FoundGameMode : FString();
	return true;
}

void FMTFWireSession::SendConnectToServer(const FMessageAddress& Worker, const FString& ServerURL)
{
	TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint;
	{
		FScopeLock Lock(&PendingLock);
		LocalEndpoint = Endpoint;
	}

	if (!LocalEndpoint.IsValid())
	{
		return;
	}

	FMTFConnectToServer* Msg = FMessageEndpoint::MakeMessage<FMTFConnectToServer>();
	Msg->SessionGuid = SessionGuid;
	Msg->ServerURL = ServerURL;
	LocalEndpoint->Send(Msg, Worker);
}

void FMTFWireSession::SendConfigure(const FMessageAddress& Worker, const FString& MapURL, const TArray<FString>& CompanionPlugins, const TMap<FString, FString>& CVarOverrides)
{
	SendConfigure(Worker, MapURL, CompanionPlugins, CVarOverrides, FMTFOpInvocation{}, FMTFOpInvocation{}, /*bRecycleSessionInPlace=*/false);
}

void FMTFWireSession::SendConfigure(const FMessageAddress& Worker, const FString& MapURL, const TArray<FString>& CompanionPlugins, const TMap<FString, FString>& CVarOverrides, const FMTFOpInvocation& InitOp, const FMTFOpInvocation& CleanupOp, bool bRecycleSessionInPlace)
{
	TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint;
	{
		FScopeLock Lock(&PendingLock);
		LocalEndpoint = Endpoint;
	}

	if (!LocalEndpoint.IsValid())
	{
		return;
	}

	FMTFWorkerConfigure* Msg = FMessageEndpoint::MakeMessage<FMTFWorkerConfigure>();
	Msg->SessionGuid = SessionGuid;
	Msg->MapURL = MapURL;
	Msg->CompanionPlugins = CompanionPlugins;
	Msg->CVarOverrides = CVarOverrides;
	const TOptional<EModularTestResolutionPreference> ResolutionPreference = UE::MTF::GetRequestedResolutionPreference();
	Msg->ResolutionPreference = ResolutionPreference.IsSet() ? LexToString(ResolutionPreference.GetValue()) : FString();
	Msg->InitOp = InitOp;
	Msg->CleanupOp = CleanupOp;
	Msg->bRecycleSessionInPlace = bRecycleSessionInPlace;

	LocalEndpoint->Send(Msg, Worker);
}

void FMTFWireSession::HandleHandshakeResponse(const FMTFHandshakeResponse& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& Context)
{
	UE_LOGF(LogMTFE2EProc, Log, "HandleHandshakeResponse bus receipt: accepted=%d sender=%ls", Msg.bAccepted ? 1 : 0, *Context->GetSender().ToString());

	if (Msg.SessionGuid != SessionGuid)
	{
		return;
	}

	TUniquePtr<TPromise<bool>> LocalPromise;
	{
		FScopeLock Lock(&PendingLock);
		if (!HandshakePromise.IsValid())
		{
			return;
		}

		if (Context->GetSender() != HandshakeWorkerAddr)
		{
			UE_LOGF(LogMTFE2EProc, Log, "HandleHandshakeResponse: dropping response from %ls - outstanding handshake is for %ls", *Context->GetSender().ToString(), *HandshakeWorkerAddr.ToString());
			return;
		}

		LocalPromise = MoveTemp(HandshakePromise);
		if (!Msg.bAccepted)
		{
			FString Combined;
			for (const FName& Drift : Msg.MissingOrDrifted)
			{
				Combined += Drift.ToString() + TEXT(" ");
			}
			HandshakeError = FString::Printf(TEXT("Handshake rejected; drifted=%ls"), *Combined);
		}
	}

	LocalPromise->SetValue(Msg.bAccepted);
}

void FMTFWireSession::HandleOpReply(const FMTFOpReply& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& Context)
{
	if (Msg.SessionGuid != SessionGuid)
	{
		return;
	}

	TPromise<FMTFOpReplyResult> Promise;
	bool bFound = false;
	{
		FScopeLock Lock(&PendingLock);
		if (FPendingOpRecord* Found = PendingOps.Find(Msg.CorrelationId))
		{
			Promise = MoveTemp(Found->Promise);
			PendingOps.Remove(Msg.CorrelationId);
			bFound = true;
		}
	}

	if (bFound)
	{
		// Sole Handling<FMTFOpReply> registration on this endpoint, no interceptors or subscribers; no other consumer reads the message after this handler. Adding a second handler or interceptor to FMTFOpReply requires removing this move.
		FMTFOpReply& Stolen = const_cast<FMTFOpReply&>(Msg);

		FMTFOpReplyResult Result;
		Result.bSucceeded = Msg.bSucceeded;
		Result.ErrorText = MoveTemp(Stolen.ErrorText);
		Result.MarshalledReturn = MoveTemp(Stolen.MarshalledReturn);
		Result.Failures = MoveTemp(Stolen.Failures);

		Promise.SetValue(MoveTemp(Result));
	}
	else
	{
		UE_LOGF(LogMTFE2EProc, Log, "WireSession: reply for correlation=%d with no pending op (duplicate reply); ignored", Msg.CorrelationId);
	}
}

void FMTFWireSession::HandleWorkerAdvertisement(const FMTFWorkerAdvertisement& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& Context)
{
	if (Msg.SessionGuid != SessionGuid)
	{
		return;
	}

	{
		FScopeLock Lock(&AdvertisedLock);
		if (RejectedSenders.Contains(Context->GetSender()))
		{
			return;
		}
	}

	bool bFirstTime = false;
	bool bFirstListenAddress = false;
	bool bWithdrewListenAddress = false;
	bool bPriorConnected = false;
	bool bConnectedKnown = false;
	bool bPriorSettled = false;
	bool bSettledKnown = false;
	{
		FScopeLock Lock(&AdvertisedLock);
		bFirstTime = !AdvertisedWorkers.Contains(Msg.RoleTag);
		AdvertisedWorkers.Add(Msg.RoleTag, Context->GetSender());
		LastAdvertisementTime.Add(Msg.RoleTag, FPlatformTime::Seconds());
		// A server whose gate closed again (a travel back through its startup flow) must not keep handing out the address it advertised before.
		if (!Msg.bAcceptingClients)
		{
			bWithdrewListenAddress = WorkerListenAddresses.Remove(Msg.RoleTag) > 0;
		}
		// Don't overwrite with empty: server's first publishes can race InitListen.
		else if (!Msg.ListenAddress.IsEmpty())
		{
			bFirstListenAddress = !WorkerListenAddresses.Contains(Msg.RoleTag);
			WorkerListenAddresses.Add(Msg.RoleTag, Msg.ListenAddress);
		}
		if (const bool* PriorFound = WorkerGameNetConnected.Find(Msg.RoleTag))
		{
			bPriorConnected = *PriorFound;
			bConnectedKnown = true;
		}
		WorkerGameNetConnected.Add(Msg.RoleTag, Msg.bGameNetConnected);
		// Empty is a real value here: the worker clears its error on reset, and refusing empty writes would strand the old text against every later suite.
		WorkerConnectErrors.Add(Msg.RoleTag, Msg.LastConnectError);
		WorkerConfigured.Add(Msg.RoleTag, Msg.bConfigured);

		if (const bool* PriorSettledFound = WorkerSettled.Find(Msg.RoleTag))
		{
			bPriorSettled = *PriorSettledFound;
			bSettledKnown = true;
		}
		WorkerSettled.Add(Msg.RoleTag, Msg.bSettled);
		WorkerCompanionsPending.Add(Msg.RoleTag, Msg.bCompanionsPending);
		WorkerSessionEmptied.Add(Msg.RoleTag, Msg.bSessionEmptiedSinceTravel);
		WorkerContentUnavailable.Add(Msg.RoleTag, Msg.bContentUnavailable);
		if (!Msg.MissingContent.IsEmpty())
		{
			WorkerMissingContent.Add(Msg.RoleTag, Msg.MissingContent);
		}
		if (!Msg.CurrentMapName.IsEmpty())
		{
			WorkerCurrentMapNames.Add(Msg.RoleTag, Msg.CurrentMapName);
			WorkerCurrentGameModePaths.Add(Msg.RoleTag, Msg.CurrentGameModePath);
		}
	}

	if (bFirstTime)
	{
		UE_LOGF(LogMTFE2EProc, Log, "HandleWorkerAdvertisement: first advertisement from role=%ls", *Msg.RoleTag.ToString());
	}
	if (bFirstListenAddress)
	{
		UE_LOGF(LogMTFE2EProc, Log, "HandleWorkerAdvertisement: role=%ls listen-address=%ls", *Msg.RoleTag.ToString(), *Msg.ListenAddress);
	}
	if (bWithdrewListenAddress)
	{
		UE_LOGF(LogMTFE2EProc, Log, "HandleWorkerAdvertisement: role=%ls not accepting clients, withdrew its listen address", *Msg.RoleTag.ToString());
	}

	// Treat unknown-prior as false: an opening ad with bGameNetConnected=true logs as 0->1.
	const bool bPriorState = bConnectedKnown ? bPriorConnected : false;
	if (bPriorState != Msg.bGameNetConnected)
	{
		UE_LOGF(LogMTFE2EProc, Log, "HandleWorkerAdvertisement: role=%ls bGameNetConnected transition %d->%d", *Msg.RoleTag.ToString(), bPriorState ? 1 : 0, Msg.bGameNetConnected ? 1 : 0);
	}

	const bool bPriorSettledState = bSettledKnown ? bPriorSettled : false;
	if (bPriorSettledState != Msg.bSettled)
	{
		UE_LOGF(LogMTFE2EProc, Log, "HandleWorkerAdvertisement: role=%ls bSettled transition %d->%d", *Msg.RoleTag.ToString(), bPriorSettledState ? 1 : 0, Msg.bSettled ? 1 : 0);
	}

	ResendStalePendingOps();
}

void FMTFWireSession::HandleWorkerLivenessPing(const FMTFWorkerLivenessPing& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& Context)
{
	if (Msg.SessionGuid != SessionGuid)
	{
		return;
	}

	{
		FScopeLock Lock(&AdvertisedLock);

		// A killed same-role worker's queued pings must not extend the surviving worker's liveness window.
		if (RejectedSenders.Contains(Context->GetSender()))
		{
			return;
		}

		LastLivenessPingTime.Add(Msg.RoleTag, FPlatformTime::Seconds());
	}

	ResendStalePendingOps();
}
