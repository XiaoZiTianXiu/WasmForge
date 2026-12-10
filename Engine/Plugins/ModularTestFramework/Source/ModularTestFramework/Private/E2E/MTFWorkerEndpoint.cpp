// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFWorkerEndpoint.h"

#include "Async/Async.h"
#include "Containers/Ticker.h"
#include "E2E/MTFE2ELog.h"
#include "HAL/Event.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "E2E/MTFHandleResolveCache.h"
#include "E2E/MTFOpDispatcher.h"
#include "E2E/MTFOpMacros.h"
#include "E2E/MTFOpRegistry.h"
#include "E2E/MTFServerReadiness.h"
#include "E2E/MTFWireMessages.h"
#include "IModularTestResolver.h"
#include "MTFOpCaptureScope.h"
#include "MTFPluginMount.h"
#include "MTFResolutionPreference.h"
#include "MTFTimeoutSettings.h"
#include "MTFTimeoutTypes.h"
#include "E2E/MTFWireSafety.h"
#include "E2E/MTFWorkerLaunchStrategy.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Features/IModularFeatures.h"
#include "INetworkMessagingExtension.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "IPAddress.h"
#include "GenericPlatform/GenericPlatformMisc.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Logging/LogMacros.h"
#include "MessageEndpointBuilder.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/Class.h"
#include "UObject/CoreNet.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectHash.h"

#if WITH_EDITOR
#include "IPythonScriptPlugin.h"
#endif

// Off-thread heartbeat: refreshes the controller's liveness signal so GT starvation does not trip the wire deadline.
class FMTFWorkerLivenessRunnable : public FRunnable
{
public:
	FMTFWorkerLivenessRunnable(TWeakPtr<FMessageEndpoint, ESPMode::ThreadSafe> InEndpoint, FGuid InSessionGuid, FName InRoleTag)
		: WeakEndpoint(InEndpoint)
		, SessionGuid(InSessionGuid)
		, RoleTag(InRoleTag)
	{
		StopEvent = FPlatformProcess::GetSynchEventFromPool();
	}

	virtual ~FMTFWorkerLivenessRunnable() override
	{
		if (StopEvent != nullptr)
		{
			FPlatformProcess::ReturnSynchEventToPool(StopEvent);
			StopEvent = nullptr;
		}
	}

	virtual uint32 Run() override
	{
		constexpr uint32 TickIntervalMs = 500;

		while (!bStop.load(std::memory_order_acquire))
		{
			if (TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> Pinned = WeakEndpoint.Pin())
			{
				FMTFWorkerLivenessPing* Msg = FMessageEndpoint::MakeMessage<FMTFWorkerLivenessPing>();
				Msg->SessionGuid = SessionGuid;
				Msg->RoleTag = RoleTag;
				Pinned->Publish(Msg, EMessageScope::Network);
			}

			StopEvent->Wait(TickIntervalMs);
		}

		return 0;
	}

	virtual void Stop() override
	{
		bStop.store(true, std::memory_order_release);
		if (StopEvent != nullptr)
		{
			StopEvent->Trigger();
		}
	}

private:
	TWeakPtr<FMessageEndpoint, ESPMode::ThreadSafe> WeakEndpoint;
	FGuid SessionGuid;
	FName RoleTag;
	std::atomic<bool> bStop = false;
	FEvent* StopEvent = nullptr;
};

TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> FMTFWorkerEndpoint::Instance;
bool FMTFWorkerEndpoint::bIsStartingInstance = false;

static constexpr float WorkerForcedExitGraceSeconds = 120.0f;
static constexpr float ParentPollSeconds = 5.0f;

// The worker's pre-exit status transmit can wedge teardown forever against a dead controller, so the graceful exit gets a hard bound.
class FMTFForcedExitFallback : public FRunnable
{
public:
	virtual uint32 Run() override
	{
		FPlatformProcess::Sleep(WorkerForcedExitGraceSeconds);

		UE_LOGF(LogMTFE2EProc, Warning, "Worker: shutdown did not complete within %.0fs of exit request; terminating process", WorkerForcedExitGraceSeconds);
		if (GLog)
		{
			GLog->Flush();
		}

		// RequestExitWithStatus(Force) left editor workers alive (re-request short-circuit); terminate directly.
		FProcHandle SelfProcess = FPlatformProcess::OpenProcess(FPlatformProcess::GetCurrentProcessId());
		FPlatformProcess::TerminateProc(SelfProcess);
		return 0;
	}
};

// Thread and runnable are leaked by design: the process is exiting and the fallback must outlive engine teardown.
static void ArmForcedExitFallback()
{
	// Shutdown requests arrive on the message-bus thread while the orphan watchdog runs on the game thread.
	static std::atomic<bool> bArmed{false};
	if (bArmed.exchange(true))
	{
		return;
	}

	FRunnableThread::Create(new FMTFForcedExitFallback(), TEXT("MTFForcedExitFallback"));
}

// GT-tick watchdogs cannot run when the game thread is wedged, so parent death also gets an OS-thread watcher.
class FMTFParentWatchdogRunnable : public FRunnable
{
public:
	explicit FMTFParentWatchdogRunnable(uint32 InParentPid)
		: ParentPid(InParentPid)
	{
	}

	virtual uint32 Run() override
	{
		while (FPlatformProcess::IsApplicationRunning(ParentPid))
		{
			FPlatformProcess::Sleep(ParentPollSeconds);
		}

		UE_LOGF(LogMTFE2EProc, Warning, "Worker: parent process %u gone (thread watchdog); requesting exit with forced fallback armed", ParentPid);

		ArmForcedExitFallback();
		FPlatformMisc::RequestExitWithStatus(/*Force=*/false, /*ReturnCode=*/0);
		return 0;
	}

private:
	uint32 ParentPid = 0;
};

// Thread and runnable are leaked by design: they must outlive any engine teardown they trigger.
static void StartParentWatchdogThread(uint32 ParentPid)
{
	FRunnableThread::Create(new FMTFParentWatchdogRunnable(ParentPid), TEXT("MTFParentWatchdog"));
}

namespace
{
	// Dormant doorbell: idle until a controller in this FApp session broadcasts FMTFWorkerBootstrap; self-filters on SessionGuid before waking.
	class FMTFWorkerBootstrapListener
	{
	public:
		bool Build()
		{
			Endpoint = FMessageEndpoint::Builder(TEXT("MTF.E2E.Bootstrap"))
				.ReceivingOnAnyThread()
				.Handling<FMTFWorkerBootstrap>(this, &FMTFWorkerBootstrapListener::HandleBootstrap)
				.Handling<FMTFWorkerCensusPing>(this, &FMTFWorkerBootstrapListener::HandleCensusPing);

			if (!Endpoint.IsValid())
			{
				return false;
			}

			// The controller broadcasts FMTFWorkerBootstrap + FMTFWorkerCensusPing, so subscribe rather than rely on a directed send.
			Endpoint->Subscribe<FMTFWorkerBootstrap>();
			Endpoint->Subscribe<FMTFWorkerCensusPing>();
			return true;
		}

		~FMTFWorkerBootstrapListener()
		{
			// SafeRelease drains in-flight handlers so the AnyThread HandleBootstrap can't dereference `this` after teardown begins.
			FMessageEndpoint::SafeRelease(Endpoint);
		}

	private:
		void HandleBootstrap(const FMTFWorkerBootstrap& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& /*Context*/)
		{
			if (Msg.SessionGuid != FApp::GetSessionId())
			{
				return;
			}

			// The controller assigns a role per worker by instance id; ignore a bootstrap that does not name this process.
			const FName* AssignedRole = Msg.InstanceRoles.Find(FApp::GetInstanceId());
			if (AssignedRole == nullptr)
			{
				return;
			}

			const FGuid SessionGuid = FApp::GetSessionId();
			const FName RoleTag = *AssignedRole;
			TArray<FModularTestUnresolvedPluginRef> CompanionRefs;
			for (const FString& Name : Msg.Companions)
			{
				if (!Name.IsEmpty())
				{
					CompanionRefs.Add(FModularTestUnresolvedPluginRef(Name));
				}
			}

			// A re-assignment cannot re-role a started endpoint (Start no-ops), so keep reporting the role this worker actually runs.
			if (WokenRoleTag == NAME_None)
			{
				WokenRoleTag = RoleTag;
			}

			// FTSTicker not AsyncTask: Start mounts companions and runs ExecPython, which deadlocks against an in-progress GC if AsyncTask drains it inside LoadMap's pre-GC FlushRenderingCommands. The ticker fires at frame start, clear of that window.
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([CompanionRefs, SessionGuid, RoleTag](float) -> bool
			{
				// Skip a tearing or mid-travel world so BootMapURL is captured from the stable worker world, not a transient one.
				UWorld* WorkerWorld = nullptr;
				if (GEngine != nullptr)
				{
					for (const FWorldContext& WorldContext : GEngine->GetWorldContexts())
					{
						UWorld* CandidateWorld = WorldContext.World();
						if (CandidateWorld == nullptr || CandidateWorld->bIsTearingDown || CandidateWorld->IsInSeamlessTravel())
						{
							continue;
						}

						if (WorldContext.WorldType == EWorldType::Game || WorldContext.WorldType == EWorldType::PIE)
						{
							WorkerWorld = CandidateWorld;
							break;
						}
					}
				}

				FMTFWorkerEndpoint::Start(SessionGuid, RoleTag, CompanionRefs, WorkerWorld, /*InParentPid=*/0, /*bInWaitForConfig=*/true);
				return false;
			}));
		}

		void HandleCensusPing(const FMTFWorkerCensusPing& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& Context)
		{
			if (Msg.SessionGuid != FApp::GetSessionId())
			{
				return;
			}

			FMTFWorkerCensusPong* Pong = FMessageEndpoint::MakeMessage<FMTFWorkerCensusPong>();
			Pong->SessionGuid = FApp::GetSessionId();
			Pong->InstanceId = FApp::GetInstanceId();
			Pong->WokenRoleTag = WokenRoleTag;
			Pong->bDedicatedServer = IsRunningDedicatedServer();

			Endpoint->Send(Pong, Context->GetSender());
		}

		TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> Endpoint;

		// Written by HandleBootstrap and read by HandleCensusPing, both serialized under the endpoint's handler lock.
		FName WokenRoleTag;
	};

	TUniquePtr<FMTFWorkerBootstrapListener> GBootstrapListener;
}

// A plugin config can ship the bus transport disabled behind an initializer this process never runs (an editor-only module re-enables it); the worker wire is bus-only, so force it back on rather than boot deaf. Reflection keeps the transport plugin a soft dependency.
static void EnsureMessageBusTransportEnabled()
{
	UClass* SettingsClass = FindObject<UClass>(nullptr, TEXT("/Script/UdpMessaging.UdpMessagingSettings"));
	if (SettingsClass == nullptr)
	{
		return;
	}

	UObject* Settings = SettingsClass->GetDefaultObject();
	FBoolProperty* EnableTransportProperty = CastField<FBoolProperty>(SettingsClass->FindPropertyByName(TEXT("EnableTransport")));
	if (Settings == nullptr || EnableTransportProperty == nullptr || EnableTransportProperty->GetPropertyValue_InContainer(Settings))
	{
		return;
	}

	IModularFeatures& ModularFeatures = IModularFeatures::Get();
	if (!ModularFeatures.IsModularFeatureAvailable(INetworkMessagingExtension::ModularFeatureName))
	{
		return;
	}

	EnableTransportProperty->SetPropertyValue_InContainer(Settings, true);
	ModularFeatures.GetModularFeature<INetworkMessagingExtension>(INetworkMessagingExtension::ModularFeatureName).RestartServices();

	UE_LOGF(LogMTFE2EProc, Warning, "Worker: message-bus transport was config-disabled; force-enabled it so the wire can reach this process");
}

void FMTFWorkerEndpoint::StartBootstrapListener()
{
	// A standalone process is in no controller's session, so nothing can ever claim it; IsStandalone() is false only when -SessionId placed us in one.
	if (FApp::IsStandalone())
	{
		return;
	}

	if (GBootstrapListener.IsValid())
	{
		return;
	}

	// Doorbell-launched workers carry no MTF.E2EWorker= cmdline, so this is their only chance to un-deafen before the bootstrap endpoint is built.
	EnsureMessageBusTransportEnabled();

	GBootstrapListener = MakeUnique<FMTFWorkerBootstrapListener>();
	if (!GBootstrapListener->Build())
	{
		GBootstrapListener.Reset();
		return;
	}

	UE_LOGF(LogMTFE2EProc, Log, "MTF bootstrap listener up (session=%ls); awaiting FMTFWorkerBootstrap", *FApp::GetSessionId().ToString(EGuidFormats::Digits));
}

void FMTFWorkerEndpoint::StopBootstrapListener()
{
	// Reset runs the listener destructor (SafeRelease) at a controlled shutdown, not late static destruction when the bus may be gone.
	GBootstrapListener.Reset();
}

void FMTFWorkerEndpoint::StartIfRequested(UWorld* InWorld)
{
	// Idempotent across map travels: refresh the cached world; only construct once.
	if (Instance.IsValid())
	{
		{
			FScopeLock Lock(&Instance->WorldLock);
			Instance->WorkerWorld = InWorld;
		}
		// Ignore transition/intermediate maps; only flip on the requested target.
		if (Instance->bConfiguredAfterTravel && InWorld != nullptr)
		{
			// Normalize both sides through GetShortName so a long-name return from GetMapName won't drift.
			const FString LoadedMapName = InWorld->GetMapName();
			const FString LoadedShort = FPackageName::GetShortName(LoadedMapName);
			if (LoadedShort.Equals(Instance->PendingTravelTargetMapName, ESearchCase::IgnoreCase))
			{
				Instance->bConfiguredAfterTravel = false;
				Instance->PendingTravelTargetMapName.Reset();
				Instance->bSessionHadClientSinceTravel = false;
				Instance->bSessionEmptiedSinceTravel = false;
				Instance->bConfigured.store(true, std::memory_order_release);
				Instance->PublishAdvertisement();
				UE_LOGF(LogMTFE2EProc, Log, "Worker: post-travel bConfigured=true emitted (map=%ls)", *LoadedShort);
			}
			else
			{
				UE_LOGF(LogMTFE2EProc, Log, "Worker: PostLoadMapWithWorld for '%ls' ignored, still waiting on '%ls'", *LoadedShort, *Instance->PendingTravelTargetMapName);
			}
		}
		return;
	}

	FString WorkerGuidStr;
	if (!FParse::Value(FCommandLine::Get(), TEXT("MTF.E2EWorker="), WorkerGuidStr))
	{
		return;
	}

	UE_LOGF(LogMTFE2EProc, Log, "StartIfRequested: parsed guid-string='%ls'", *WorkerGuidStr);

	FGuid Guid;
	if (!FGuid::Parse(WorkerGuidStr, Guid))
	{
		UE_LOGF(LogMTFE2EProc, Warning, "Worker: could not parse MTF.E2EWorker guid from '%ls'", *WorkerGuidStr);
		return;
	}

	UE_LOGF(LogMTFE2EProc, Log, "StartIfRequested: FGuid::Parse OK; guid=%ls", *Guid.ToString(EGuidFormats::Digits));

	EnsureMessageBusTransportEnabled();

	uint32 ParentPid = 0;
	FParse::Value(FCommandLine::Get(), TEXT("MTF.E2EWorker.ParentPid="), ParentPid);

	const bool bWaitForConfig = FParse::Param(FCommandLine::Get(), TEXT("MTF.E2EWorker.WaitForConfig"));

	// Companions are ExplicitlyLoaded=true so -EnablePlugins= doesn't cover them; Start mounts them before endpoint construction so handshake UCLASS lookups resolve.
	TArray<FModularTestUnresolvedPluginRef> CompanionRefs;
	FString CompanionsRaw;
	if (FParse::Value(FCommandLine::Get(), TEXT("MTF.E2EWorker.TestCompanions="), CompanionsRaw, /*bShouldStopOnSeparator=*/false) && !CompanionsRaw.IsEmpty())
	{
		TArray<FString> CompanionNames;
		CompanionsRaw.ParseIntoArray(CompanionNames, TEXT(","), /*CullEmpty=*/true);
		for (const FString& Name : CompanionNames)
		{
			CompanionRefs.Add(FModularTestUnresolvedPluginRef(Name));
		}
	}

	FName RoleTag;
	if (IsRunningDedicatedServer())
	{
		RoleTag = UE::MTF::E2E::NAME_Server;
	}
	else
	{
		int32 ClientIndex = 0;
		FParse::Value(FCommandLine::Get(), TEXT("MTF.E2EWorker.Index="), ClientIndex);
		RoleTag = UE::MTF::E2E::ClientRoleName(ClientIndex);
	}

	Start(Guid, RoleTag, CompanionRefs, InWorld, ParentPid, bWaitForConfig);
}

void FMTFWorkerEndpoint::Start(const FGuid& InSessionGuid, FName InRoleTag, const TArray<FModularTestUnresolvedPluginRef>& Companions, UWorld* InWorld, uint32 InParentPid, bool bInWaitForConfig)
{
	// Start mutates the static Instance with no lock; the launch path and the bootstrap ticker both call it on the game thread.
	check(IsInGameThread());

	if (Instance.IsValid() || bIsStartingInstance)
	{
		return;
	}

	// Capture boot map URL now; InWorld may not be valid inside an async resolver callback.
	FString CapturedBootMapURL;
	if (InWorld != nullptr)
	{
		CapturedBootMapURL = InWorld->GetOutermost()->GetName();
		if (AGameModeBase* BootGameMode = InWorld->GetAuthGameMode())
		{
			CapturedBootMapURL += TEXT("?Game=") + BootGameMode->GetClass()->GetPathName();
		}
	}

	bIsStartingInstance = true;

	// Mount companions before endpoint construction so handshake UCLASS lookups resolve.
	// LocalModularTestResolver fires OnComplete synchronously so construction and Activate() happen before this function returns.
	TWeakObjectPtr<UWorld> WeakInWorld(InWorld);
	UE::MTF::MountTestCompanions(
		Companions,
		[InSessionGuid, InRoleTag, InParentPid, bInWaitForConfig, CapturedBootMapURL, WeakInWorld, RequestedCompanions = Companions]
		(TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>> LoadedCompanions) mutable
		{
			check(IsInGameThread());
			UE_LOGF(LogMTFE2EProc, Log, "FMTFWorkerEndpoint::Start: constructing endpoint (role=%ls parent-pid=%u wait-for-config=%d)", *InRoleTag.ToString(), InParentPid, bInWaitForConfig ? 1 : 0);

			Instance = MakeShareable(new FMTFWorkerEndpoint(InSessionGuid, InRoleTag, InParentPid, bInWaitForConfig, WeakInWorld.Get()));

			TArray<FModularTestUnresolvedPluginRef> StillUnresolved = Instance->MergeResolvedCompanions(RequestedCompanions, LoadedCompanions, /*bLogUnresolved=*/true);

			Instance->BootMapURL = CapturedBootMapURL;

			// Seed the retry set before Activate: its first advertisement must not report companions mounted while they resolve.
			if (!StillUnresolved.IsEmpty())
			{
				Instance->StartCompanionRetryTicker(MoveTemp(StillUnresolved));
			}

			Instance->Activate();

			bIsStartingInstance = false;
		});
}

void FMTFWorkerEndpoint::Shutdown()
{
	Instance.Reset();
	bIsStartingInstance = false;
}

FMTFWorkerEndpoint::FMTFWorkerEndpoint(const FGuid& InSessionGuid, FName InRoleTag, uint32 InParentPid, bool bInWaitForConfig, UWorld* InWorld)
	: SessionGuid(InSessionGuid)
	, RoleTag(InRoleTag)
	, ParentPid(InParentPid)
	, bWaitForConfig(bInWaitForConfig)
	, bConfigured(!bInWaitForConfig)
	, WorkerWorld(InWorld)
{
	// AnyThread dispatch: handlers must not queue behind frame work or handshakes miss windows.
	Endpoint = FMessageEndpoint::Builder(TEXT("MTF.E2E.Worker"))
		.ReceivingOnAnyThread()
		.Handling<FMTFHandshakeRequest>(this, &FMTFWorkerEndpoint::HandleHandshake)
		.Handling<FMTFOpDispatch>(this, &FMTFWorkerEndpoint::HandleOpDispatch)
		.Handling<FMTFOpDispatchByHash>(this, &FMTFWorkerEndpoint::HandleOpDispatchByHash)
		.Handling<FMTFShutdownRequest>(this, &FMTFWorkerEndpoint::HandleShutdown)
		.Handling<FMTFConnectToServer>(this, &FMTFWorkerEndpoint::HandleConnectToServer)
		.Handling<FMTFWorkerConfigure>(this, &FMTFWorkerEndpoint::HandleConfigure)
		.Handling<FMTFWorkerReset>(this, &FMTFWorkerEndpoint::HandleReset)
		.Handling<FMTFDisconnectFromServer>(this, &FMTFWorkerEndpoint::HandleDisconnectFromServer);
}

void FMTFWorkerEndpoint::Activate()
{
	if (!Endpoint.IsValid())
	{
		UE_LOGF(LogMTFE2EProc, Error, "Worker: FMessageEndpoint::Build returned null (messaging module unavailable?)");
		return;
	}

	// Controller waits on advertisement before sending FMTFHandshakeRequest; ExecPython companion scripts here so @unreal.uclass handlers exist before TryFindTypeSlow runs.
	DiscoverContentLanguageHandlers();

	// AsWeak() requires construction via MakeShareable to have completed.
	TWeakPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> WeakSelf = AsWeak();
	PublishAdvertisement();
	AdvertisementHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([WeakSelf](float /*DeltaTime*/) -> bool
		{
			if (TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> Pinned = WeakSelf.Pin())
			{
				Pinned->PublishAdvertisement();
				return true;
			}
			return false;
		}),
		/*InDelay=*/0.5f);

	if (ParentPid != 0)
	{
		WatchdogHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateLambda([WeakSelf](float DeltaTime) -> bool
			{
				if (TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> Pinned = WeakSelf.Pin())
				{
					return Pinned->OrphanWatchdogTick(DeltaTime);
				}
				return false;
			}),
			/*InDelay=*/2.0f);

		StartParentWatchdogThread(ParentPid);
	}

	LivenessRunnable = MakeUnique<FMTFWorkerLivenessRunnable>(Endpoint.ToWeakPtr(), SessionGuid, RoleTag);
	LivenessThread = FRunnableThread::Create(LivenessRunnable.Get(), TEXT("MTFE2EWorkerLiveness"), 64 * 1024, TPri_Normal);

	UE_LOGF(LogMTFE2EProc, Log, "Worker endpoint up (guid=%ls role=%ls parent-pid=%u)", *SessionGuid.ToString(EGuidFormats::Digits), *RoleTag.ToString(), ParentPid);
}

void FMTFWorkerEndpoint::DiscoverContentLanguageHandlers()
{
#if WITH_EDITOR
	if (TestCompanionPlugins.Num() == 0)
	{
		return;
	}

	IPythonScriptPlugin* PythonPlugin = IPythonScriptPlugin::Get();
	if (PythonPlugin == nullptr)
	{
		UE_LOGF(LogMTFE2EProc, Log, "Worker: PythonScriptPlugin module not loaded; skipping content-language handler discovery");
		return;
	}

	PythonPlugin->ForceEnablePythonAtRuntime();
	if (!PythonPlugin->IsPythonAvailable())
	{
		UE_LOGF(LogMTFE2EProc, Log, "Worker: Python not available; skipping content-language handler discovery");
		return;
	}

	IPluginManager& PluginManager = IPluginManager::Get();

	for (const FString& CompanionName : TestCompanionPlugins)
	{
		TSharedPtr<IPlugin> Plugin = PluginManager.FindPlugin(CompanionName);
		if (!Plugin.IsValid())
		{
			UE_LOGF(LogMTFE2EProc, Log, "Worker: DiscoverContentLanguageHandlers companion '%ls' not found; skipping", *CompanionName);
			continue;
		}

		const FString TestsDir = FPaths::Combine(Plugin->GetContentDir(), TEXT("Python"), TEXT("Tests"));

		TArray<FString> PyFiles;
		IFileManager::Get().FindFilesRecursive(PyFiles, *TestsDir, TEXT("*.py"), /*Files=*/true, /*Directories=*/false);

		for (const FString& PyFile : PyFiles)
		{
			// Key by full lowercase path: Windows filesystems are case-insensitive and the same file must never exec twice.
			FString ScriptKey = FPaths::ConvertRelativePathToFull(PyFile);
			ScriptKey.ToLowerInline();

			if (ExecutedCompanionScripts.Contains(ScriptKey))
			{
				UE_LOGF(LogMTFE2EProc, Log, "Worker: DiscoverContentLanguageHandlers '%ls' already executed; skipping ExecPython", *ScriptKey);
				continue;
			}

			FPythonCommandEx PythonCommand;
			PythonCommand.Command = PyFile;
			PythonCommand.ExecutionMode = EPythonCommandExecutionMode::ExecuteFile;
			PythonCommand.FileExecutionScope = EPythonFileExecutionScope::Public;

			const bool bSucceeded = PythonPlugin->ExecPythonCommandEx(PythonCommand);
			if (bSucceeded)
			{
				ExecutedCompanionScripts.Add(ScriptKey);
				UE_LOGF(LogMTFE2EProc, Log, "Worker: ExecPython '%ls' OK", *PyFile);
			}
			else
			{
				UE_LOGF(LogMTFE2EProc, Error, "Worker: ExecPython '%ls' FAILED: %ls", *PyFile, *PythonCommand.CommandResult);
			}
		}
	}
#endif
}

TArray<FModularTestUnresolvedPluginRef> FMTFWorkerEndpoint::MergeResolvedCompanions(const TArray<FModularTestUnresolvedPluginRef>& RequestedCompanions, const TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>& LoadedCompanions, bool bLogUnresolved)
{
	for (const TPair<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>& Pair : LoadedCompanions)
	{
		TestCompanionPlugins.AddUnique(Pair.Value->GetResolvedName());
	}

	// A repeated companion ref resolves to a new, independent handle each time. Keep whichever handle is
	// already tracked rather than overwrite it: some resolvers' UnloadPlugins tears down the plugin
	// unconditionally once mounted, with no awareness of a second live handle for the same plugin, so
	// explicitly releasing the "old" one here is not safe in general. Letting the redundant new handle
	// drop instead is safe for every resolver - it never was the only live reference to anything.
	for (const TPair<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>& Pair : LoadedCompanions)
	{
		if (!TestCompanionHandles.Contains(Pair.Key))
		{
			TestCompanionHandles.Add(Pair.Key, Pair.Value);
		}
	}

	TArray<FModularTestUnresolvedPluginRef> StillUnresolved;
	for (const FModularTestUnresolvedPluginRef& Requested : RequestedCompanions)
	{
		if (LoadedCompanions.Contains(Requested))
		{
			continue;
		}

		if (bLogUnresolved)
		{
			UE_LOGF(LogMTFE2EProc, Warning, "Worker: companion '%ls' not resolved", *Requested.ToString());
		}

		StillUnresolved.Add(Requested);
	}

	return StillUnresolved;
}

void FMTFWorkerEndpoint::StartCompanionRetryTicker(TArray<FModularTestUnresolvedPluginRef> UnresolvedCompanions)
{
	for (const FModularTestUnresolvedPluginRef& Unresolved : UnresolvedCompanions)
	{
		CompanionsPendingRetry.AddUnique(Unresolved);
	}

	// Always refresh, even when merging into an already-running ticker: a companion added here gets the full budget, not whatever's left of an earlier batch's window.
	CompanionRetryStartSeconds = FPlatformTime::Seconds();
	CompanionRetryTimeoutSeconds = UMTFTimeoutSettings::Get()->CompanionRetrySeconds * UE::MTF::GetEffectiveTimeoutScale();

	if (CompanionRetryHandle.IsValid())
	{
		return;
	}

	bCompanionRetryInFlight = false;

	static constexpr float CompanionRetryTickIntervalSeconds = 2.0f;

	TWeakPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> WeakSelf = AsWeak();
	CompanionRetryHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateLambda([WeakSelf](float DeltaTime) -> bool
		{
			TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> Self = WeakSelf.Pin();
			return Self.IsValid() && Self->CompanionRetryTick(DeltaTime);
		}),
		CompanionRetryTickIntervalSeconds);
}

bool FMTFWorkerEndpoint::CompanionRetryTick(float DeltaTime)
{
	UE_LOGF(LogMTFE2EProc, Log, "Worker: companion retry tick, %d pending, in-flight=%d, elapsed=%.1fs/%.1fs", CompanionsPendingRetry.Num(), bCompanionRetryInFlight, FPlatformTime::Seconds() - CompanionRetryStartSeconds, CompanionRetryTimeoutSeconds);

	if (CompanionsPendingRetry.IsEmpty())
	{
		// FTSTicker unregisters this delegate on a false return, but never touches our own handle - reset it ourselves so StartCompanionRetryTicker's IsValid() guard doesn't wrongly think this ticker is still alive.
		CompanionRetryHandle.Reset();
		return false;
	}

	if (!UE::MTF::AreTimeoutsSuppressed() && FPlatformTime::Seconds() - CompanionRetryStartSeconds > CompanionRetryTimeoutSeconds)
	{
		UE_LOGF(LogMTFE2EProc, Error, "Worker: giving up retrying %d unresolved companion(s)", CompanionsPendingRetry.Num());
		CompanionsPendingRetry.Reset();
		CompanionRetryHandle.Reset();

		// An attempt dispatched moments ago may still complete after this point; bump so its stale-generation branch discards the result instead of mounting a companion this worker just declared given up on.
		++CompanionRetryGeneration;

		return false;
	}

	if (bCompanionRetryInFlight)
	{
		return true;
	}

	bCompanionRetryInFlight = true;

	const uint32 DispatchedGeneration = CompanionRetryGeneration;
	TWeakPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> WeakSelf = AsWeak();
	UE::MTF::MountTestCompanions(CompanionsPendingRetry, [WeakSelf, DispatchedGeneration](TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>> LoadedCompanions)
	{
		check(IsInGameThread());

		TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> Self = WeakSelf.Pin();
		if (!Self.IsValid())
		{
			return;
		}

		// Stale generation: HandleReset/HandleConfigure moved on, or this retry itself already gave up on timeout.
		if (Self->CompanionRetryGeneration != DispatchedGeneration)
		{
			if (!LoadedCompanions.IsEmpty())
			{
				// A newer HandleConfigure may have already resolved and tracked its own handle for the same
				// plugin while this stale attempt was in flight; releasing this one too could tear the plugin
				// down out from under it, for a resolver whose unload isn't aware of other live handles. Only
				// release what nothing else currently tracks.
				TArray<TSharedRef<IModularTestResolvedPluginHandle>> HandlesToRelease;
				for (const TPair<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>>& Pair : LoadedCompanions)
				{
					if (!Self->TestCompanionHandles.Contains(Pair.Key))
					{
						HandlesToRelease.Add(Pair.Value);
					}
				}

				if (!HandlesToRelease.IsEmpty())
				{
					UE_LOGF(LogMTFE2EProc, Log, "Worker: stale companion retry resolved %d companion(s) after the suite moved on; releasing them unused", HandlesToRelease.Num());

					UE::MTF::UnmountTestCompanions(HandlesToRelease, [](TArray<FString>, TArray<FModularTestUnloadPluginResult> Results)
					{
						for (const FModularTestUnloadPluginResult& Result : Results)
						{
							if (!Result.UnloadedNameOrError.HasValue())
							{
								UE_LOGF(LogMTFE2EProc, Error, "Worker: failed to release stale retry companion '%ls': %ls", *Result.Handle->GetResolvedName(), *Result.UnloadedNameOrError.GetError().ToString());
							}
						}
					});
				}
			}

			return;
		}

		Self->bCompanionRetryInFlight = false;

		const bool bAnyResolved = !LoadedCompanions.IsEmpty();
		Self->CompanionsPendingRetry = Self->MergeResolvedCompanions(Self->CompanionsPendingRetry, LoadedCompanions, /*bLogUnresolved=*/false);

		if (bAnyResolved)
		{
			Self->DiscoverContentLanguageHandlers();
		}
	},
	[WeakSelf, DispatchedGeneration]()
	{
		TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> Self = WeakSelf.Pin();
		return !Self.IsValid() || Self->CompanionRetryGeneration != DispatchedGeneration;
	},
	TEXT("[ModularTestRunner.Worker.Retry]"));

	return true;
}

FMTFWorkerEndpoint::~FMTFWorkerEndpoint()
{
	UE_LOGF(LogMTFE2EProc, Log, "Worker: endpoint destroyed, %d companion retries still pending", CompanionsPendingRetry.Num());

	if (AdvertisementHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(AdvertisementHandle);
		AdvertisementHandle.Reset();
	}

	if (WatchdogHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(WatchdogHandle);
		WatchdogHandle.Reset();
	}

	if (CompanionRetryHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(CompanionRetryHandle);
		CompanionRetryHandle.Reset();
	}

	// Kill before SafeRelease so Run()'s WeakEndpoint.Pin() + Publish can't race the endpoint teardown.
	if (LivenessThread != nullptr)
	{
		LivenessThread->Kill(/*bShouldWait=*/true);
		delete LivenessThread;
		LivenessThread = nullptr;
	}
	LivenessRunnable.Reset();

	// SafeRelease drains in-flight handlers under HandlersCS so the bus thread can't dereference `this` after our members start tearing down.
	FMessageEndpoint::SafeRelease(Endpoint);

	{
		FScopeLock Lock(&CacheLock);
		OpHandlerCache.Reset();
	}
}

void FMTFWorkerEndpoint::AddReferencedObjects(FReferenceCollector& Collector)
{
	FScopeLock Lock(&CacheLock);
	for (TPair<FName, TObjectPtr<UObject>>& Pair : OpHandlerCache)
	{
		Collector.AddReferencedObject(Pair.Value);
	}
}

FString FMTFWorkerEndpoint::GetReferencerName() const
{
	return TEXT("FMTFWorkerEndpoint");
}

void FMTFWorkerEndpoint::HandleHandshake(const FMTFHandshakeRequest& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& Context)
{
	UE_LOGF(LogMTFE2EProc, Log, "Worker[%ls]: HandleHandshake bus receipt: msg-guid=%ls self-guid=%ls sender=%ls", *RoleTag.ToString(), *Msg.SessionGuid.ToString(EGuidFormats::Digits), *SessionGuid.ToString(EGuidFormats::Digits), *Context->GetSender().ToString());

	if (Msg.SessionGuid != SessionGuid)
	{
		return;
	}

	// UClass lookups race GC + class registration on AnyThread; bounce to game thread.
	TWeakPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> WeakSelf = AsWeak();
	const FGuid CapturedSessionGuid = SessionGuid;
	TArray<FMTFHandshakeEntry> Expected = Msg.Expected;
	const FMessageAddress Sender = Context->GetSender();

	AsyncTask(ENamedThreads::GameThread, [WeakSelf, CapturedSessionGuid, Expected = MoveTemp(Expected), Sender]() mutable
	{
		TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> Self = WeakSelf.Pin();
		if (!Self.IsValid())
		{
			return;
		}

		TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint = Self->Endpoint;
		if (!LocalEndpoint.IsValid())
		{
			return;
		}

		UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleHandshake received (%d expected entries)", Expected.Num());

		// FRepLayout cache state can produce cross-process drift on the same function signature; -MTF.E2E.AllowChecksumDrift opts into permissive accept.
		static const bool bAllowChecksumDrift = FParse::Param(FCommandLine::Get(), TEXT("MTF.E2E.AllowChecksumDrift"));

		FClassNetCacheMgr CacheMgr;
		FMTFHandshakeResponse* Resp = FMessageEndpoint::MakeMessage<FMTFHandshakeResponse>();
		Resp->SessionGuid = CapturedSessionGuid;
		Resp->bAccepted = true;

		for (const FMTFHandshakeEntry& Entry : Expected)
		{
			// Controller enumerates ALL UMTF op-handler subclasses globally; worker only mounts the per-test set. Classes the worker doesn't have are simply ones this test won't dispatch - dispatch-time lookup catches any real use. Don't fail handshake on absence.
			UClass* Cls = UClass::TryFindTypeSlow<UClass>(Entry.HandlerClass.ToString());
			if (!Cls)
			{
				UE_LOGF(LogMTFE2EProc, Verbose, "Worker: skipping handshake entry, class not on worker: '%ls'", *Entry.HandlerClass.ToString());
				continue;
			}

			UFunction* Fn = Cls->FindFunctionByName(Entry.FunctionName);
			if (!Fn)
			{
				UE_LOGF(LogMTFE2EProc, Error, "Worker: function NOT FOUND '%ls' on class '%ls'", *Entry.FunctionName.ToString(), *Entry.HandlerClass.ToString());
				Resp->MissingOrDrifted.Add(Entry.FunctionName);
				Resp->bAccepted = false;
				continue;
			}

			FString WireSafetyError;
			if (!UE::MTF::ValidateUFunctionWireSafety(Fn, WireSafetyError))
			{
				UE_LOGF(LogMTFE2EProc, Error, "Worker: wire-safety violation on %ls::%ls: %ls", *Entry.HandlerClass.ToString(), *Entry.FunctionName.ToString(), *WireSafetyError);
				Resp->MissingOrDrifted.Add(Entry.FunctionName);
				Resp->bAccepted = false;
				continue;
			}

			const uint32 LocalChecksum = CacheMgr.GetFunctionChecksum(Fn, /*InitialChecksum=*/0);
			if (LocalChecksum != Entry.Checksum)
			{
				if (bAllowChecksumDrift)
				{
					UE_LOGF(LogMTFE2EProc, Warning, "Worker: checksum drift on %ls::%ls (local=0x%08x, expected=0x%08x); accepted (-MTF.E2E.AllowChecksumDrift)", *Entry.HandlerClass.ToString(), *Entry.FunctionName.ToString(), LocalChecksum, Entry.Checksum);
				}
				else
				{
					UE_LOGF(LogMTFE2EProc, Error, "Worker: checksum drift on %ls::%ls (local=0x%08x, expected=0x%08x); rejecting handshake", *Entry.HandlerClass.ToString(), *Entry.FunctionName.ToString(), LocalChecksum, Entry.Checksum);
					Resp->MissingOrDrifted.Add(Entry.FunctionName);
					Resp->bAccepted = false;
				}
			}
			else
			{
				UE_LOGF(LogMTFE2EProc, Log, "Worker: handshake entry OK: %ls::%ls", *Entry.HandlerClass.ToString(), *Entry.FunctionName.ToString());
			}
		}

		const bool bAccepted = Resp->bAccepted;
		LocalEndpoint->Send(Resp, Sender);
		UE_LOGF(LogMTFE2EProc, Log, "Worker[%ls]: handshake response sent (accepted=%d) to %ls", *Self->RoleTag.ToString(), bAccepted ? 1 : 0, *Sender.ToString());

		// Flush so handshake-rejection logs survive a controller TerminateProc.
		if (GLog)
		{
			GLog->Flush();
		}
	});
}

void FMTFWorkerEndpoint::HandleOpDispatch(const FMTFOpDispatch& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& Context)
{
	UE_LOGF(LogMTFE2EProc, Log, "Worker[%ls]: op dispatch bus receipt: correlation=%d handler=%ls fn=%ls msg-guid=%ls self-guid=%ls", *RoleTag.ToString(), Msg.CorrelationId, *Msg.HandlerClass.ToString(), *Msg.FunctionName.ToString(), *Msg.SessionGuid.ToString(EGuidFormats::Digits), *SessionGuid.ToString(EGuidFormats::Digits));

	if (Msg.SessionGuid != SessionGuid)
	{
		return;
	}

	if (ConsumeDuplicateOpDispatch(Msg.CorrelationId, Context->GetSender()))
	{
		return;
	}

	// Op execution must run on game thread (ProcessEvent / actor spawn / CVar callbacks all check thread affinity); WeakSelf-pin guards bus->game enqueue.
	TWeakPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> WeakSelf = AsWeak();
	const FGuid CapturedSessionGuid = SessionGuid;
	const FName HandlerClass = Msg.HandlerClass;
	const FName FunctionName = Msg.FunctionName;
	const int32 CorrelationId = Msg.CorrelationId;
	TArray<uint8> ArgBytes = Msg.MarshalledArgs;
	const FMessageAddress Sender = Context->GetSender();

	AsyncTask(ENamedThreads::GameThread, [WeakSelf, CapturedSessionGuid, HandlerClass, FunctionName, CorrelationId, Args = MoveTemp(ArgBytes), Sender]() mutable
	{
		TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> Self = WeakSelf.Pin();
		if (!Self.IsValid())
		{
			return;
		}

		// Snapshot Endpoint to avoid IsValid->Send racing dtor-side Reset; mirrors HandleHandshake.
		TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint = Self->Endpoint;
		if (!LocalEndpoint.IsValid())
		{
			// Un-mark in-flight so a controller resend is not dropped as a stuck duplicate once the endpoint is back.
			FScopeLock DedupLock(&Self->OpDedupLock);
			Self->InFlightOpCorrelations.Remove(CorrelationId);
			return;
		}

		UE_LOGF(LogMTFE2EProc, Log, "Worker: op execute begin correlation=%d handler=%ls fn=%ls", CorrelationId, *HandlerClass.ToString(), *FunctionName.ToString());

		FMTFOpReply ReplyValue;
		ReplyValue.SessionGuid = CapturedSessionGuid;
		ReplyValue.CorrelationId = CorrelationId;
		ReplyValue.bSucceeded = false;

		UObject* Handler = nullptr;
		{
			FScopeLock Lock(&Self->CacheLock);
			if (TObjectPtr<UObject>* Existing = Self->OpHandlerCache.Find(HandlerClass))
			{
				Handler = Existing->Get();
			}
		}

		if (Handler == nullptr)
		{
			UClass* Cls = UClass::TryFindTypeSlow<UClass>(HandlerClass.ToString());
			if (Cls == nullptr)
			{
				ReplyValue.ErrorText = FString::Printf(TEXT("Handler class '%ls' not found"), *HandlerClass.ToString());
				Self->CacheAndSendOpReply(LocalEndpoint, Sender, MoveTemp(ReplyValue));
				return;
			}
			// NewObject runs UObject ctors and GC hooks; keep it outside CacheLock. Re-check after construction in case a concurrent dispatch added the same class.
			UObject* NewHandler = NewObject<UObject>(GetTransientPackage(), Cls);
			{
				FScopeLock Lock(&Self->CacheLock);
				if (TObjectPtr<UObject>* Existing = Self->OpHandlerCache.Find(HandlerClass))
				{
					Handler = Existing->Get();
				}
				else
				{
					Self->OpHandlerCache.Add(HandlerClass, NewHandler);
					Handler = NewHandler;
				}
			}
		}

		FString ErrorText;
		TArray<uint8> ReplyBytes;

		UE::MTF::Private::FMTFOpCaptureScope CaptureScope;

		if (UE::MTF::ExecuteOpOnWorker(Handler, FunctionName, Args, ReplyBytes, ErrorText))
		{
			ReplyValue.bSucceeded = true;
			ReplyValue.MarshalledReturn = MoveTemp(ReplyBytes);
		}
		else
		{
			ReplyValue.ErrorText = MoveTemp(ErrorText);
		}

		ReplyValue.Failures = CaptureScope.ConsumeFailures();

		Self->CacheAndSendOpReply(LocalEndpoint, Sender, MoveTemp(ReplyValue));
	});
}

void FMTFWorkerEndpoint::HandleOpDispatchByHash(const FMTFOpDispatchByHash& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& Context)
{
	UE_LOGF(LogMTFE2EProc, Log, "Worker[%ls]: op dispatch bus receipt: correlation=%d hash=%llu serverSide=%d msg-guid=%ls self-guid=%ls", *RoleTag.ToString(), Msg.CorrelationId, static_cast<uint64>(Msg.OpHash), Msg.bServerSide ? 1 : 0, *Msg.SessionGuid.ToString(EGuidFormats::Digits), *SessionGuid.ToString(EGuidFormats::Digits));

	if (Msg.SessionGuid != SessionGuid)
	{
		return;
	}

	if (ConsumeDuplicateOpDispatch(Msg.CorrelationId, Context->GetSender()))
	{
		return;
	}

	TWeakPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> WeakSelf = AsWeak();
	const FGuid CapturedSessionGuid = SessionGuid;
	const uint64 OpHash = static_cast<uint64>(Msg.OpHash);
	const bool bServerSide = Msg.bServerSide;
	const int32 CorrelationId = Msg.CorrelationId;
	TArray<uint8> ArgBytes = Msg.MarshalledArgs;
	const FMessageAddress Sender = Context->GetSender();

	AsyncTask(ENamedThreads::GameThread, [WeakSelf, CapturedSessionGuid, OpHash, bServerSide, CorrelationId, Args = MoveTemp(ArgBytes), Sender]() mutable
	{
		TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> Self = WeakSelf.Pin();
		if (!Self.IsValid())
		{
			return;
		}

		TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint = Self->Endpoint;
		if (!LocalEndpoint.IsValid())
		{
			// Un-mark in-flight so a controller resend is not dropped as a stuck duplicate once the endpoint is back.
			FScopeLock DedupLock(&Self->OpDedupLock);
			Self->InFlightOpCorrelations.Remove(CorrelationId);
			return;
		}

		UE_LOGF(LogMTFE2EProc, Log, "Worker: op execute begin correlation=%d hash=%llu serverSide=%d", CorrelationId, OpHash, bServerSide ? 1 : 0);

		FMTFOpReply ReplyValue;
		ReplyValue.SessionGuid = CapturedSessionGuid;
		ReplyValue.CorrelationId = CorrelationId;
		ReplyValue.bSucceeded = false;

		UE::MTF::FOpHandler* Handler = bServerSide
			? UE::MTF::GetServerOpRegistry().Find(OpHash)
			: UE::MTF::GetClientOpRegistry().Find(OpHash);

		if (Handler == nullptr || Handler->TrampolineFn == nullptr)
		{
			ReplyValue.ErrorText = FString::Printf(TEXT("Worker has no %ls registration for op hash %llu"), bServerSide ? TEXT("server") : TEXT("client"), OpHash);
			Self->CacheAndSendOpReply(LocalEndpoint, Sender, MoveTemp(ReplyValue));
			return;
		}

		UWorld* World = nullptr;
		{
			FScopeLock Lock(&Self->WorldLock);
			World = Self->WorkerWorld.Get();
		}

		FString ErrorText;
		TArray<uint8> ReplyBytes;

		UE::MTF::Private::FMTFOpCaptureScope CaptureScope;

		Handler->TrampolineFn(World, Args, ReplyBytes, ErrorText);

		if (ErrorText.IsEmpty())
		{
			ReplyValue.bSucceeded = true;
			ReplyValue.MarshalledReturn = MoveTemp(ReplyBytes);
		}
		else
		{
			ReplyValue.ErrorText = MoveTemp(ErrorText);
		}

		ReplyValue.Failures = CaptureScope.ConsumeFailures();

		Self->CacheAndSendOpReply(LocalEndpoint, Sender, MoveTemp(ReplyValue));
	});
}

bool FMTFWorkerEndpoint::ConsumeDuplicateOpDispatch(int32 CorrelationId, const FMessageAddress& Sender)
{
	FMTFOpReply CachedReply;
	{
		FScopeLock Lock(&OpDedupLock);

		if (const FMTFOpReply* Cached = CachedOpReplies.Find(CorrelationId))
		{
			CachedReply = *Cached;
		}
		else if (InFlightOpCorrelations.Contains(CorrelationId))
		{
			UE_LOGF(LogMTFE2EProc, Log, "Worker: op correlation=%d still in flight; dropping duplicate dispatch", CorrelationId);
			return true;
		}
		else if (CorrelationId <= MaxCompletedOpCorrelation)
		{
			// Ids are monotonic and ops complete in dispatch order, so an id at or below the completed floor with no cached reply is a stale duplicate nobody waits on; executing it would double-run a side-effecting op.
			UE_LOGF(LogMTFE2EProc, Log, "Worker: op correlation=%d at or below completed floor %d with no cached reply; dropping stale duplicate", CorrelationId, MaxCompletedOpCorrelation);
			return true;
		}
		else
		{
			InFlightOpCorrelations.Add(CorrelationId);
			return false;
		}
	}

	TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint = Endpoint;
	if (!LocalEndpoint.IsValid())
	{
		return true;
	}

	FMTFOpReply* Reply = FMessageEndpoint::MakeMessage<FMTFOpReply>();
	*Reply = MoveTemp(CachedReply);
	LocalEndpoint->Send(Reply, Sender);

	UE_LOGF(LogMTFE2EProc, Log, "Worker: op correlation=%d duplicate dispatch; replayed cached reply", CorrelationId);
	return true;
}

void FMTFWorkerEndpoint::CacheAndSendOpReply(const TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe>& LocalEndpoint, const FMessageAddress& Sender, FMTFOpReply&& ReplyValue)
{
	constexpr int32 MaxCachedOpReplies = 16;

	const int32 CorrelationId = ReplyValue.CorrelationId;
	const bool bSucceeded = ReplyValue.bSucceeded;

	{
		FScopeLock Lock(&OpDedupLock);

		InFlightOpCorrelations.Remove(CorrelationId);
		MaxCompletedOpCorrelation = FMath::Max(MaxCompletedOpCorrelation, CorrelationId);
		CachedOpReplies.Add(CorrelationId, ReplyValue);
		CachedOpReplyOrder.Add(CorrelationId);

		while (CachedOpReplyOrder.Num() > MaxCachedOpReplies)
		{
			CachedOpReplies.Remove(CachedOpReplyOrder[0]);
			CachedOpReplyOrder.RemoveAt(0);
		}
	}

	FMTFOpReply* Reply = FMessageEndpoint::MakeMessage<FMTFOpReply>();
	*Reply = MoveTemp(ReplyValue);
	LocalEndpoint->Send(Reply, Sender);

	UE_LOGF(LogMTFE2EProc, Log, "Worker: op reply sent correlation=%d ok=%d", CorrelationId, bSucceeded ? 1 : 0);
}

void FMTFWorkerEndpoint::HandleShutdown(const FMTFShutdownRequest& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& Context)
{
	if (Msg.SessionGuid != SessionGuid)
	{
		return;
	}

	UE_LOGF(LogMTFE2EProc, Log, "Worker: shutdown requested by controller; exiting");

	bConfigured.store(false, std::memory_order_release);

	ArmForcedExitFallback();
	FPlatformMisc::RequestExitWithStatus(/*Force=*/false, /*ReturnCode=*/0);
}

bool FMTFWorkerEndpoint::OrphanWatchdogTick(float DeltaTime)
{
	if (ParentPid == 0)
	{
		return false;
	}

	if (!FPlatformProcess::IsApplicationRunning(ParentPid))
	{
		UE_LOGF(LogMTFE2EProc, Log, "Worker: parent process %u gone; self-terminating", ParentPid);

		bConfigured.store(false, std::memory_order_release);
		bConfiguredAfterTravel = false;
		PublishAdvertisement();

		ArmForcedExitFallback();
		FPlatformMisc::RequestExitWithStatus(/*Force=*/false, /*ReturnCode=*/0);
		return false;
	}

	return true;
}

bool FMTFWorkerEndpoint::IsSettled() const
{
	UWorld* World = nullptr;
	{
		FScopeLock Lock(&WorldLock);
		World = WorkerWorld.Get();
	}

	if (World == nullptr || !World->AreActorsInitialized())
	{
		return false;
	}

	if (IsAsyncLoading())
	{
		return false;
	}

	return true;
}

void FMTFWorkerEndpoint::PublishAdvertisement()
{
	TSharedPtr<FMessageEndpoint, ESPMode::ThreadSafe> LocalEndpoint = Endpoint;
	if (!LocalEndpoint.IsValid())
	{
		return;
	}

	UWorld* World = nullptr;
	{
		FScopeLock Lock(&WorldLock);
		World = WorkerWorld.Get();
	}

	FMTFWorkerAdvertisement* Msg = FMessageEndpoint::MakeMessage<FMTFWorkerAdvertisement>();
	Msg->SessionGuid = SessionGuid;
	Msg->RoleTag = RoleTag;
	Msg->bConfigured = bConfigured.load(std::memory_order_acquire);
	Msg->bSettled = IsSettled();
	Msg->bCompanionsPending = !CompanionsPendingRetry.IsEmpty();

	// Re-read live NetDriver each publish (BindNextPort fallback).
	if (RoleTag == UE::MTF::E2E::NAME_Server)
	{
		const bool bAcceptingClients = World == nullptr || UE::MTF::E2E::IsServerAcceptingClients(*World);
		if (bAcceptingClients != bAdvertisedAcceptingClients)
		{
			bAdvertisedAcceptingClients = bAcceptingClients;
			if (bAcceptingClients)
			{
				UE_LOGF(LogMTFE2EProc, Log, "Worker: server gate open, advertising the listen address");
			}
			else
			{
				UE_LOGF(LogMTFE2EProc, Log, "Worker: server withholding the listen address until the project's server gate opens");
			}
		}
		Msg->bAcceptingClients = bAcceptingClients;

		if (World != nullptr)
		{
			Msg->CurrentMapName = FPackageName::GetShortName(World->GetMapName());

			if (AGameModeBase* CurrentGameMode = World->GetAuthGameMode())
			{
				Msg->CurrentGameModePath = CurrentGameMode->GetClass()->GetPathName();
			}

			if (UNetDriver* NetDriver = World->GetNetDriver())
			{
				if (NetDriver->ClientConnections.Num() > 0)
				{
					bSessionHadClientSinceTravel = true;
				}
				else if (bSessionHadClientSinceTravel)
				{
					bSessionEmptiedSinceTravel = true;
				}

				TSharedPtr<const FInternetAddr> Addr = bAcceptingClients ? NetDriver->GetLocalAddr() : nullptr;
				if (Addr.IsValid())
				{
					const int32 BoundPort = Addr->GetPort();
					if (BoundPort != 0)
					{
						TSharedRef<FInternetAddr> AdvertisedAddr = Addr->Clone();

						// A wildcard bind is unreachable as a connect target, so substitute the family's loopback for the same-box pool workers it implies; a concrete bind (e.g. -multihome) is advertised as-is because a multihomed client cannot reach loopback.
						if (!AdvertisedAddr->IsValid())
						{
							AdvertisedAddr->SetLoopbackAddress();

							// SetLoopbackAddress clears the port.
							AdvertisedAddr->SetPort(BoundPort);
						}

						Msg->ListenAddress = AdvertisedAddr->ToString(/*bAppendPort=*/true);
					}
				}
			}
		}

		Msg->bSessionEmptiedSinceTravel = bSessionEmptiedSinceTravel;
		Msg->bContentUnavailable = bContentUnavailable;
		Msg->MissingContent = MissingContent;
	}
	else
	{
		// ServerConnection is null until Browse, reaches USOCK_Open after handshake.
		bool bConnected = false;
		const TCHAR* NullStep = TEXT("World");
		int32 ConnStateValue = static_cast<int32>(USOCK_Invalid);
		if (World != nullptr)
		{
			NullStep = TEXT("NetDriver");
			if (UNetDriver* NetDriver = World->GetNetDriver())
			{
				NullStep = TEXT("ServerConnection");
				if (UNetConnection* ServerConn = NetDriver->ServerConnection)
				{
					ConnStateValue = static_cast<int32>(ServerConn->GetConnectionState());
					bConnected = (ServerConn->GetConnectionState() == USOCK_Open);
					NullStep = TEXT("");
				}
			}
		}
		Msg->bGameNetConnected = bConnected;

		constexpr double NotConnectedLogIntervalSeconds = 5.0;
		if (bConnected != bWasGameNetConnected)
		{
			UE_LOGF(LogMTFE2EProc, Log, "Worker: GameNet transition role=%ls connected=%d state=%d", *RoleTag.ToString(), bConnected ? 1 : 0, ConnStateValue);
		}
		else if (!bConnected)
		{
			const double Now = FPlatformTime::Seconds();
			if ((Now - LastNotConnectedLogTime) > NotConnectedLogIntervalSeconds)
			{
				LastNotConnectedLogTime = Now;
				UE_LOGF(LogMTFE2EProc, Log, "Worker: GameNet still disconnected role=%ls null=%ls state=%d", *RoleTag.ToString(), NullStep, ConnStateValue);
			}
		}
		bWasGameNetConnected = bConnected;

		FScopeLock Lock(&ConnectErrorLock);
		Msg->LastConnectError = LastConnectError;
	}

	LocalEndpoint->Publish(Msg, EMessageScope::Network);
}

void FMTFWorkerEndpoint::HandleConnectToServer(const FMTFConnectToServer& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& Context)
{
	if (Msg.SessionGuid != SessionGuid)
	{
		return;
	}

	if (RoleTag == UE::MTF::E2E::NAME_Server)
	{
		UE_LOGF(LogMTFE2EProc, Warning, "Worker: ignoring FMTFConnectToServer on server role %ls", *RoleTag.ToString());
		return;
	}

	const FString ServerURL = Msg.ServerURL;
	UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleConnectToServer received url='%ls'", *ServerURL);

	// Use SetClientTravel (queues into WorldContext.TravelURL) - direct Browse here races a still-spinning prior NetDriver tick.
	TWeakPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> WeakSelf = AsWeak();
	AsyncTask(ENamedThreads::GameThread, [WeakSelf, ServerURL]()
	{
		TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> Self = WeakSelf.Pin();
		if (!Self.IsValid())
		{
			return;
		}

		UWorld* World = nullptr;
		{
			FScopeLock Lock(&Self->WorldLock);
			World = Self->WorkerWorld.Get();
		}

		FString FailureReason;
		if (GEngine == nullptr || World == nullptr)
		{
			// Mid-travel map swap leaves the world transiently null; the controller re-dispatches connect, so drop instead of failing the join terminally.
			UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleConnectToServer dropped - no world during map transition (url='%ls')", *ServerURL);
			return;
		}
		else if (World->WorldType != EWorldType::Game)
		{
			FailureReason = FString::Printf(TEXT("WorldType is %d, not Game; cannot SetClientTravel to %ls"),
				static_cast<int32>(World->WorldType), *ServerURL);
		}
		else
		{
			UNetDriver* NetDriver = World->GetNetDriver();
			UNetConnection* ServerConnection = NetDriver != nullptr ? ToRawPtr(NetDriver->ServerConnection) : nullptr;

			// LowLevelGetRemoteAddress returns bare host:port; ServerURL may carry ?options (NoTimeouts, TimeoutScale).
			FString ServerHostPort = ServerURL;
			int32 OptionsIndex = INDEX_NONE;
			if (ServerHostPort.FindChar(TEXT('?'), OptionsIndex))
			{
				ServerHostPort.LeftInline(OptionsIndex);
			}

			FWorldContext* WorldContext = GEngine->GetWorldContextFromWorld(World);
			const bool bTravelInProgress = WorldContext != nullptr && (WorldContext->PendingNetGame != nullptr || !WorldContext->TravelURL.IsEmpty());

			if (ServerConnection != nullptr && ServerConnection->LowLevelGetRemoteAddress(/*bAppendPort=*/true) == ServerHostPort)
			{
				// A pending connection to the target address is a join in flight; re-traveling would reset the handshake every controller retry.
				UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleConnectToServer already connected/connecting to %ls (state=%d) - leaving connection alone", *ServerURL, static_cast<int32>(ServerConnection->GetConnectionState()));
			}
			else if (bTravelInProgress)
			{
				// Controller re-dispatches connect on a timer; restarting a travel that is still progressing would reset it every retry.
				UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleConnectToServer travel already in progress - leaving it alone (url='%ls')", *ServerURL);
			}
			else
			{
				// SetClientTravel can re-enter (OnPreClientTravel -> LoadMap -> StartIfRequested); World may be torn down after this call.
				GEngine->SetClientTravel(World, *ServerURL, TRAVEL_Absolute);
				UE_LOGF(LogMTFE2EProc, Log, "Worker: SetClientTravel queued url='%ls'", *ServerURL);
			}
		}

		if (!FailureReason.IsEmpty())
		{
			UE_LOGF(LogMTFE2EProc, Error, "Worker: %ls", *FailureReason);
			FScopeLock Lock(&Self->ConnectErrorLock);
			Self->LastConnectError = MoveTemp(FailureReason);
		}
	});
}

static bool IsTravelMapInCook(const FString& TravelURL, FString& OutMapPackage)
{
	OutMapPackage = TravelURL;

	int32 QueryIndex = INDEX_NONE;
	if (OutMapPackage.FindChar(TEXT('?'), QueryIndex))
	{
		OutMapPackage.LeftInline(QueryIndex);
	}

	// DoesPackageExist resolves filesystem-then-iostore, so it is correct on both editor (uncooked .umap) and cooked (iostore paks) workers.
	return OutMapPackage.IsEmpty() || FPackageName::DoesPackageExist(OutMapPackage);
}

void FMTFWorkerEndpoint::HandleConfigure(const FMTFWorkerConfigure& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& Context)
{
	if (Msg.SessionGuid != SessionGuid)
	{
		return;
	}

	if (bConfigured.load(std::memory_order_acquire))
	{
		UE_LOGF(LogMTFE2EProc, Warning, "Worker: configure ignored - already configured");
		return;
	}

	UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleConfigure received (%d companion plugin(s), MapURL='%ls', %d cvar override(s), InitOp=%llu, CleanupOp=%llu)", Msg.CompanionPlugins.Num(), *Msg.MapURL, Msg.CVarOverrides.Num(), static_cast<uint64>(Msg.InitOp.OpHash), static_cast<uint64>(Msg.CleanupOp.OpHash));

	const TArray<FString> CompanionPlugins = Msg.CompanionPlugins;
	const FString MapURL = Msg.MapURL;
	const TMap<FString, FString> CVarOverrides = Msg.CVarOverrides;
	const FString ResolutionPreferenceStr = Msg.ResolutionPreference;
	const FMTFOpInvocation InitOp = Msg.InitOp;
	const FMTFOpInvocation CleanupOp = Msg.CleanupOp;
	const bool bRecycleSessionInPlace = Msg.bRecycleSessionInPlace;

	// FTSTicker not AsyncTask: AsyncTask drains inside LoadMap's pre-GC FlushRenderingCommands, where companion ExecPython deadlocks Python reinstancing against the in-progress GC.
	TWeakPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> WeakSelf = AsWeak();
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakSelf, CompanionPlugins, MapURL, CVarOverrides, ResolutionPreferenceStr, InitOp, CleanupOp, bRecycleSessionInPlace](float) -> bool
	{
		TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> Self = WeakSelf.Pin();
		if (!Self.IsValid())
		{
			return false;
		}

		// Bumped here, on GameThread, not at message receipt: a prior generation's retry may still be in flight, and this must land before it can be mistaken for the new one.
		++Self->CompanionRetryGeneration;
		Self->bCompanionRetryInFlight = false;

		// Reused warm slot: clear the prior suite's verdicts before this Configure's probe runs; Foreign lifetimes never receive Reset, so this is their only clear point.
		Self->bContentUnavailable = false;
		Self->MissingContent.Reset();

		// This Configure's companion list is authoritative, so an earlier set must not outlive it and keep this worker
		// advertising as unmounted. Named here because anything dropped is only retried again if this Configure asks for it.
		if (!Self->CompanionsPendingRetry.IsEmpty())
		{
			TArray<FString> DroppedNames;
			for (const FModularTestUnresolvedPluginRef& Dropped : Self->CompanionsPendingRetry)
			{
				DroppedNames.Add(Dropped.ToString());
			}

			UE_LOGF(LogMTFE2EProc, Display, "Worker: Configure supersedes %d companion(s) still being retried: %ls", Self->CompanionsPendingRetry.Num(), *FString::Join(DroppedNames, TEXT(", ")));
		}

		if (Self->CompanionRetryHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(Self->CompanionRetryHandle);
			Self->CompanionRetryHandle.Reset();
		}

		Self->CompanionsPendingRetry.Reset();
		{
			FScopeLock Lock(&Self->ConnectErrorLock);
			Self->LastConnectError.Reset();
		}

		// Pre-spawned workers never see -MTF.ResolutionPreference= on their launch cmdline (they're generic until assigned), so the controller's live
		// choice rides Configure instead; applied here, on GameThread, before the mount below reads it back out. Set unconditionally (unset on an
		// empty/unparseable string) so a warm-reused worker never keeps a prior suite's override once its controller stops requesting one.
		EModularTestResolutionPreference ParsedResolutionPreference;
		UE::MTF::SetRequestedResolutionPreferenceOverride(UE::MTF::TryParseResolutionPreference(ResolutionPreferenceStr, ParsedResolutionPreference)
			? TOptional<EModularTestResolutionPreference>(ParsedResolutionPreference)
			: TOptional<EModularTestResolutionPreference>());

		TArray<FModularTestUnresolvedPluginRef> CompanionRefs;
		for (const FString& Name : CompanionPlugins)
		{
			if (!Name.IsEmpty())
			{
				CompanionRefs.Add(FModularTestUnresolvedPluginRef(Name));
			}
		}

		// LocalModularTestResolver fires OnComplete synchronously so all post-mount work happens before MountTestCompanions returns.
		UE::MTF::MountTestCompanions(CompanionRefs, [WeakSelf, MapURL, CVarOverrides, InitOp, CleanupOp, bRecycleSessionInPlace, CompanionRefs]
			(TMap<FModularTestUnresolvedPluginRef, TSharedRef<IModularTestResolvedPluginHandle>> LoadedCompanions) mutable
		{
			check(IsInGameThread());
			TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> Self = WeakSelf.Pin();
			if (!Self.IsValid())
			{
				return;
			}

			// Re-run discovery now that companions are mounted.
			TArray<FModularTestUnresolvedPluginRef> StillUnresolved = Self->MergeResolvedCompanions(CompanionRefs, LoadedCompanions, /*bLogUnresolved=*/true);

			Self->DiscoverContentLanguageHandlers();

			if (!StillUnresolved.IsEmpty())
			{
				Self->StartCompanionRetryTicker(MoveTemp(StillUnresolved));
			}

			for (const TPair<FString, FString>& Override : CVarOverrides)
			{
				IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Override.Key);
				if (CVar == nullptr)
				{
					UE_LOGF(LogMTFE2EProc, Warning, "Worker: HandleConfigure cvar '%ls' not found; skipping", *Override.Key);
					continue;
				}

				CVar->Set(*Override.Value, ECVF_SetByGameOverride);

				const uint32 OwnerPriority = CVar->GetFlags() & ECVF_SetByMask;
				if (OwnerPriority > static_cast<uint32>(ECVF_SetByGameOverride))
				{
					UE_LOGF(LogMTFE2EProc, Error, "Worker: HandleConfigure cvar '%ls' Set outranked by higher-priority source; wanted='%ls' (try unsetting cmdline / console override)", *Override.Key, *Override.Value);
					continue;
				}

				Self->AppliedCVarOverrideNames.AddUnique(Override.Key);
				UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleConfigure applied cvar '%ls'='%ls'", *Override.Key, *Override.Value);
			}

			if (InitOp.IsSet())
			{
				TMap<uint64, UE::MTF::FOpHandler>& InitRegistry = InitOp.bServerSide
					? UE::MTF::GetServerOpRegistry()
					: UE::MTF::GetClientOpRegistry();
				UE::MTF::FOpHandler* InitHandler = InitRegistry.Find(static_cast<uint64>(InitOp.OpHash));

				bool bInitFailed = false;
				FString InitFailureReason;

				if (InitHandler == nullptr || InitHandler->TrampolineFn == nullptr)
				{
					UE_LOGF(LogMTFE2EProc, Error, "Worker: HandleConfigure InitOp hash=%llu not registered in %ls registry", static_cast<uint64>(InitOp.OpHash), InitOp.bServerSide ? TEXT("server") : TEXT("client"));
					InitFailureReason = FString::Printf(TEXT("InitOp hash=%llu missing on worker"), static_cast<uint64>(InitOp.OpHash));
					bInitFailed = true;
				}
				else
				{
					UWorld* InitWorld = nullptr;
					{
						FScopeLock Lock(&Self->WorldLock);
						InitWorld = Self->WorkerWorld.Get();
					}

					FString InitErrorText;
					TArray<uint8> InitReplyBytes;
					InitHandler->TrampolineFn(InitWorld, InitOp.MarshalledArgs, InitReplyBytes, InitErrorText);

					if (!InitErrorText.IsEmpty())
					{
						UE_LOGF(LogMTFE2EProc, Error, "Worker: HandleConfigure InitOp hash=%llu failed: %ls", static_cast<uint64>(InitOp.OpHash), *InitErrorText);
						InitFailureReason = MoveTemp(InitErrorText);
						bInitFailed = true;
					}
					else
					{
						UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleConfigure InitOp hash=%llu dispatched OK", static_cast<uint64>(InitOp.OpHash));
					}
				}

				// Unwind the CVars + companions + cache we just installed so a bus message that lands during the RequestExit window sees an honest bConfigured=false slot, not a half-configured one.
				if (bInitFailed)
				{
					{
						FScopeLock Lock(&Self->ConnectErrorLock);
						Self->LastConnectError = MoveTemp(InitFailureReason);
					}

					for (const FString& Name : Self->AppliedCVarOverrideNames)
					{
						IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name);
						if (CVar != nullptr)
						{
							CVar->Unset(ECVF_SetByGameOverride);
						}
					}
					Self->AppliedCVarOverrideNames.Reset();

					Self->TestCompanionPlugins.Reset();

					{
						FScopeLock Lock(&Self->CacheLock);
						Self->OpHandlerCache.Reset();
					}

					UE_LOGF(LogMTFE2EProc, Error, "Worker: HandleConfigure init failed - requesting exit so the pool replaces this slot");
					Self->PublishAdvertisement();
					FPlatformMisc::RequestExit(false);
					return;
				}
			}

			if (CleanupOp.IsSet())
			{
				Self->StoredCleanupOp = CleanupOp;
				Self->bHasStoredCleanupOp = true;

				UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleConfigure stored CleanupOp hash=%llu for next Reset", static_cast<uint64>(CleanupOp.OpHash));
			}

			if (Self->RoleTag != UE::MTF::E2E::NAME_Server || MapURL.IsEmpty())
			{
				// Client side: client travel waits for FMTFConnectToServer with the bound port. Server with empty MapURL: stay on current map.
				Self->bConfigured.store(true, std::memory_order_release);
				Self->PublishAdvertisement();
				return;
			}

			// Configure can land mid-travel (warm reuse); tick until a world exists instead of wedging the slot on a transient null.
			constexpr double WorldWaitDeadlineSeconds = 120.0;
			const double WorldWaitStartTime = FPlatformTime::Seconds();
			TWeakPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> TravelWeakSelf = WeakSelf;

			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([TravelWeakSelf, MapURL, bRecycleSessionInPlace, WorldWaitStartTime](float) -> bool
			{
				TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> Self = TravelWeakSelf.Pin();
				if (!Self.IsValid())
				{
					return false;
				}

				UWorld* World = nullptr;
				{
					FScopeLock Lock(&Self->WorldLock);
					World = Self->WorkerWorld.Get();
				}

				if (World == nullptr)
				{
					if (FPlatformTime::Seconds() - WorldWaitStartTime > WorldWaitDeadlineSeconds)
					{
						const FString FailureReason = FString::Printf(TEXT("no world available for ServerTravel to '%ls' after %.0fs"), *MapURL, WorldWaitDeadlineSeconds);

						UE_LOGF(LogMTFE2EProc, Error, "Worker: %ls", *FailureReason);
						FScopeLock Lock(&Self->ConnectErrorLock);
						Self->LastConnectError = FailureReason;
						return false;
					}

					return true;
				}

				// Same-map skip: project GameSession code that re-registers plugins on ServerTravel can crash after a companion mount.
				// Both sides go through GetShortName so long-name vs short-name returns from GetMapName can't drift.
				const FString CurrentMapName = FPackageName::GetShortName(World->GetMapName());

				FString TargetMapName;
				FString TargetGameModePath;
				UE::MTF::E2E::ParseServerMapURL(MapURL, TargetMapName, TargetGameModePath);

				FString CurrentGameModePath;
				if (AGameModeBase* CurrentGameMode = World->GetAuthGameMode())
				{
					CurrentGameModePath = CurrentGameMode->GetClass()->GetPathName();
				}

				const bool bMapMatches = CurrentMapName.Equals(TargetMapName, ESearchCase::IgnoreCase);
				const bool bGameModeMatches = !TargetGameModePath.IsEmpty() && CurrentGameModePath.Equals(TargetGameModePath, ESearchCase::IgnoreCase);

				const bool bWorldSettled = Self->IsSettled();

				// Recycles always travel: the reset's ResetLevel destroyed player pawns and can wedge the game mode's spawn flow, and only a travel fully restores the world. A travel queued into a fresh boot load wedges the loader, so fresh boots skip.
				const bool bForceRecycleTravel = bRecycleSessionInPlace && bMapMatches && bGameModeMatches;

				UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleConfigure ServerTravel CurrentMap='%ls' TargetMap='%ls' CurrentGM='%ls' TargetGM='%ls' recycle=%d emptied=%d settled=%d", *CurrentMapName, *TargetMapName, *CurrentGameModePath, *TargetGameModePath, bRecycleSessionInPlace ? 1 : 0, Self->bSessionEmptiedSinceTravel ? 1 : 0, bWorldSettled ? 1 : 0);

				if (bMapMatches && bGameModeMatches && !bForceRecycleTravel)
				{
					UE_LOGF(LogMTFE2EProc, Log, "Worker: configure target map '%ls' + GameMode '%ls' match current; skipping ServerTravel", *TargetMapName, *TargetGameModePath);
					Self->bConfigured.store(true, std::memory_order_release);
					Self->PublishAdvertisement();
					return false;
				}

				FString TravelURL = MapURL;
				FString TravelTargetMapName = TargetMapName;

				// Recycle: one travel to the CURRENT map gives a fresh GameSession + beacon host so the project's preload re-travel does not stack a second content-load cycle.
				if (bForceRecycleTravel)
				{
					const FString CurrentMapPackage = World->GetOutermost()->GetName();
					const FString RecycleGameModePath = !CurrentGameModePath.IsEmpty() ? CurrentGameModePath : TargetGameModePath;

					TravelURL = FString::Printf(TEXT("%ls?listen?Game=%ls?NoSeamlessTravel"), *CurrentMapPackage, *RecycleGameModePath);
					TravelTargetMapName = CurrentMapName;
				}

				FString TravelMapPackage;
				if (!IsTravelMapInCook(TravelURL, TravelMapPackage))
				{
					Self->bContentUnavailable = true;
					Self->MissingContent = FString::Printf(TEXT("map '%ls'"), *TravelMapPackage);

					UE_LOGF(LogMTFE2EProc, Display, "Worker: configure target map '%ls' absent from this cook; skipping ServerTravel, reporting content unavailable", *TravelMapPackage);
					Self->PublishAdvertisement();
					return false;
				}

				World->ServerTravel(TravelURL, /*bAbsolute=*/true);
				UE_LOGF(LogMTFE2EProc, Log, "Worker: ServerTravel queued url='%ls'", *TravelURL);
				Self->PendingTravelTargetMapName = TravelTargetMapName;
				Self->bConfiguredAfterTravel = true;
				return false;
			}), 0.5f);
		}); // close MountTestCompanions OnComplete callback

		return false;
	}));
}

void FMTFWorkerEndpoint::HandleReset(const FMTFWorkerReset& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& Context)
{
	if (Msg.SessionGuid != SessionGuid)
	{
		return;
	}

	UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleReset received");

	// FTSTicker not AsyncTask: AsyncTask drains mid-RunTickGroup and races FTickFunctions ResetLevel destroys.
	TWeakPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> WeakSelf = AsWeak();
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakSelf](float)
	{
		TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> Self = WeakSelf.Pin();
		if (!Self.IsValid())
		{
			return false;
		}

		// Bumped here, on GameThread, not at message receipt: a prior generation's retry may still be in flight, and this must land before it can be mistaken for the new one.
		++Self->CompanionRetryGeneration;

		const double StartTime = FPlatformTime::Seconds();

		UWorld* World = nullptr;
		{
			FScopeLock Lock(&Self->WorldLock);
			World = Self->WorkerWorld.Get();
		}

		bool bCleanupFailed = false;

		if (Self->bHasStoredCleanupOp)
		{
			if (World == nullptr)
			{
				UE_LOGF(LogMTFE2EProc, Error, "Worker: HandleReset CleanupOp hash=%llu skipped - World is null", static_cast<uint64>(Self->StoredCleanupOp.OpHash));
				bCleanupFailed = true;
			}
			else
			{
				TMap<uint64, UE::MTF::FOpHandler>& CleanupRegistry = Self->StoredCleanupOp.bServerSide
					? UE::MTF::GetServerOpRegistry()
					: UE::MTF::GetClientOpRegistry();
				UE::MTF::FOpHandler* CleanupHandler = CleanupRegistry.Find(static_cast<uint64>(Self->StoredCleanupOp.OpHash));

				if (CleanupHandler == nullptr || CleanupHandler->TrampolineFn == nullptr)
				{
					UE_LOGF(LogMTFE2EProc, Error, "Worker: HandleReset CleanupOp hash=%llu not registered", static_cast<uint64>(Self->StoredCleanupOp.OpHash));
					bCleanupFailed = true;
				}
				else
				{
					FString CleanupErrorText;
					TArray<uint8> CleanupReplyBytes;
					CleanupHandler->TrampolineFn(World, Self->StoredCleanupOp.MarshalledArgs, CleanupReplyBytes, CleanupErrorText);

					if (!CleanupErrorText.IsEmpty())
					{
						UE_LOGF(LogMTFE2EProc, Error, "Worker: HandleReset CleanupOp hash=%llu failed: %ls", static_cast<uint64>(Self->StoredCleanupOp.OpHash), *CleanupErrorText);
						bCleanupFailed = true;
					}
					else
					{
						UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleReset CleanupOp hash=%llu dispatched OK", static_cast<uint64>(Self->StoredCleanupOp.OpHash));
					}
				}
			}

			Self->StoredCleanupOp = FMTFOpInvocation{};
			Self->bHasStoredCleanupOp = false;
		}

		{
			FScopeLock Lock(&Self->CacheLock);
			Self->OpHandlerCache.Reset();
		}

		{
			FScopeLock Lock(&Self->OpDedupLock);
			Self->InFlightOpCorrelations.Reset();
			Self->CachedOpReplies.Reset();
			Self->CachedOpReplyOrder.Reset();
		}

		for (const FString& Name : Self->AppliedCVarOverrideNames)
		{
			IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name);
			if (CVar != nullptr)
			{
				CVar->Unset(ECVF_SetByGameOverride);
			}
		}
		Self->AppliedCVarOverrideNames.Reset();

		if (Self->CompanionRetryHandle.IsValid())
		{
			FTSTicker::GetCoreTicker().RemoveTicker(Self->CompanionRetryHandle);
			Self->CompanionRetryHandle.Reset();
		}

		Self->CompanionsPendingRetry.Reset();
		Self->bCompanionRetryInFlight = false;

		Self->TestCompanionPlugins.Reset();

		Self->bConfigured.store(false, std::memory_order_release);
		Self->bConfiguredAfterTravel = false;
		Self->PendingTravelTargetMapName.Reset();

		// A reset worker must stop asserting the previous configuration's verdicts: a stale content-unavailable silently skips the next suite, and a stale connect error fails it with the wrong text.
		Self->bContentUnavailable = false;
		Self->MissingContent.Reset();
		{
			FScopeLock Lock(&Self->ConnectErrorLock);
			Self->LastConnectError.Reset();
		}

		// Cleanup failed - publish bConfigured=false so the controller sees an honest state then exit; recycling a worker whose cleanup did not run risks silent test contamination.
		if (bCleanupFailed)
		{
			UE_LOGF(LogMTFE2EProc, Error, "Worker: HandleReset cleanup failed - requesting exit so the pool replaces this slot");
			Self->PublishAdvertisement();
			FPlatformMisc::RequestExit(false);
			return false;
		}

		if (World == nullptr)
		{
			UE_LOGF(LogMTFE2EProc, Error, "Worker: HandleReset has no world - requesting exit so the pool replaces this slot");
			Self->PublishAdvertisement();
			FPlatformMisc::RequestExit(false);
			return false;
		}

		AGameModeBase* GameMode = World->GetAuthGameMode();
		if (GameMode != nullptr)
		{
			GameMode->ResetLevel();
		}
		else
		{
			UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleReset on non-authoritative world; level reset not applicable");
		}

		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

		UE::MTF::Private::FMTFHandleResolveCache::Get().Clear();

		Self->PublishAdvertisement();

		UE_LOGF(LogMTFE2EProc, Log, "Worker: reset complete (wall=%.3fs)", FPlatformTime::Seconds() - StartTime);
		return false;
	}), 0.0f);
}

void FMTFWorkerEndpoint::HandleDisconnectFromServer(const FMTFDisconnectFromServer& Msg, const TSharedRef<IMessageContext, ESPMode::ThreadSafe>& Context)
{
	if (Msg.SessionGuid != SessionGuid)
	{
		return;
	}

	UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleDisconnectFromServer received");

	TWeakPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> WeakSelf = AsWeak();
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakSelf](float)
	{
		TSharedPtr<FMTFWorkerEndpoint, ESPMode::ThreadSafe> Self = WeakSelf.Pin();
		if (!Self.IsValid())
		{
			return false;
		}

		if (Self->RoleTag == UE::MTF::E2E::NAME_Server)
		{
			UE_LOGF(LogMTFE2EProc, Warning, "Worker: HandleDisconnectFromServer ignored on Server role - tearing down the listen socket would orphan client connections");
			return false;
		}

		UWorld* World = nullptr;
		{
			FScopeLock Lock(&Self->WorldLock);
			World = Self->WorkerWorld.Get();
		}

		if (World == nullptr)
		{
			UE_LOGF(LogMTFE2EProc, Warning, "Worker: HandleDisconnectFromServer - World is null");
			return false;
		}

		UNetDriver* NetDriver = World->GetNetDriver();
		const bool bHasServerConnection = NetDriver != nullptr && NetDriver->ServerConnection != nullptr;

		// Client travel is the orderly session-leave flow; a raw NetDriver teardown leaves pawn/ability/component state ticking against a vanished session.
		if (bHasServerConnection && GEngine != nullptr && !Self->BootMapURL.IsEmpty())
		{
			GEngine->SetClientTravel(World, *Self->BootMapURL, TRAVEL_Absolute);
			UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleDisconnectFromServer - leaving session via client travel to '%ls'", *Self->BootMapURL);
			return false;
		}

		if (NetDriver == nullptr)
		{
			UE_LOGF(LogMTFE2EProc, Warning, "Worker: HandleDisconnectFromServer - no GameNetDriver");
			return false;
		}

		// UDP has no FIN so UNetConnection::Timeout is the only natural close path; Shutdown forces CloseBunch + FlushNet synchronously.
		NetDriver->Shutdown();

		UE_LOGF(LogMTFE2EProc, Log, "Worker: HandleDisconnectFromServer - GameNetDriver shutdown complete");
		return false;
	}), 0.0f);
}
