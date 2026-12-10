// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasViewportStreamer.h"
#include "UnrealCanvasGBufferCapture.h"
#include "SceneCaptureService.h"
#include "UnrealCanvasBridgeModule.h"
#include "UnrealCanvasViewportSharedOutput.h"
#include "Editor.h"
#include "Editor/EditorPerformanceSettings.h"
#include "Misc/App.h"
#include "UnrealEngine.h"
#include "Engine/World.h"
#include "LevelEditorViewport.h"
#include "Modules/ModuleManager.h"
#include "SocketSubsystem.h"
#include "Misc/ScopeLock.h"
#include "SceneViewExtension.h"
#include "Subsystems/EditorSubsystemBlueprintLibrary.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "HAL/IConsoleManager.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "Settings/LevelEditorViewportSettings.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "SEditorViewport.h"

// Wire proto version — keep in lockstep with the server's VIEWPORT_PROTO_VERSION + WebUI VIEWPORT_BINARY_VERSION.
static constexpr uint8 GUnrealCanvasViewportProtoVersion = 2;

namespace UE::UnrealCanvasBridge::ViewportStream
{
	static_assert(NavigationMessageBytes == 2 + 3 * sizeof(float), "A navigation message is a tag, an op and three floats");

	/** Navigation input waiting for the game thread past this many is dropped, as after a long hitch. */
	static constexpr int32 MaxPendingNavigation = 1024;

	/** A gesture with no input for this long has ended, for a client that went away mid-gesture. */
	static constexpr double NavigationIdleSeconds = 0.5;

	/** Appends the message whose op byte is at Payload, unless its op is unknown or a value is not finite or too large. */
	static void ReadNavigationMessage(const uint8* Payload, TArray<FNavigationInput>& OutInputs)
	{
		const uint8 Op = Payload[0];
		if (Op < static_cast<uint8>(ENavigationOp::Look) || Op > static_cast<uint8>(ENavigationOp::Pan))
		{
			return;
		}
		float Values[3];
		FMemory::Memcpy(Values, Payload + 1, sizeof(Values));
		for (const float Value : Values)
		{
			if (!FMath::IsFinite(Value) || FMath::Abs(Value) > MaxNavigationValue)
			{
				return;
			}
		}
		OutInputs.Add(FNavigationInput{static_cast<ENavigationOp>(Op), Values[0], Values[1], Values[2]});
	}

	/** A viewport that gets less than this share of a window's growth was measured mid-resize. */
	static constexpr double MinViewportShare = 0.05;
	static constexpr int32 MinWindowExtent = 64;
	static constexpr int32 MaxWindowExtent = 16384;
	/** Window resizes per Start before the viewport is left at the size it has. */
	static constexpr int32 MaxSizingSteps = 8;
	/** How long a resize may take to reach the viewport before the next one is made anyway. */
	static constexpr double SizingStepSeconds = 0.5;

	int32 NextWindowExtent(int32 Target, int32 Window, int32 Viewport, int32 PreviousWindow, int32 PreviousViewport)
	{
		double Share = 1.0;
		if (PreviousWindow > 0 && Window != PreviousWindow)
		{
			const double Measured = static_cast<double>(Viewport - PreviousViewport) / static_cast<double>(Window - PreviousWindow);
			if (Measured >= MinViewportShare && Measured <= 1.0)
			{
				Share = Measured;
			}
		}
		const int32 Next = Window + FMath::RoundToInt32(static_cast<double>(Target - Viewport) / Share);
		return FMath::Clamp(Next, MinWindowExtent, MaxWindowExtent);
	}

	double NextAverageFrameMs(double AverageMs, double FrameMs)
	{
		return AverageMs > 0.0 ? AverageMs * 0.9 + FrameMs * 0.1 : FrameMs;
	}

	int32 FClientRequests::GetFreeBytes() const
	{
		return MaxHeldBytes - HeldBytes.Num();
	}

	void FClientRequests::Receive(TConstArrayView<uint8> Bytes, TArray<FNavigationInput>& OutInputs)
	{
		HeldBytes.Append(Bytes.GetData(), Bytes.Num());
		int32 Read = 0;
		while (Read < HeldBytes.Num())
		{
			const uint8 Byte = HeldBytes[Read];
			if (Byte == NavigationTag && bSendsNavigation)
			{
				if (HeldBytes.Num() - Read < NavigationMessageBytes)
				{
					break;
				}
				ReadNavigationMessage(&HeldBytes[Read + 1], OutInputs);
				Read += NavigationMessageBytes;
				continue;
			}
			if (Byte == RequestByte)
			{
				if (bPendingRequest)
				{
					break;
				}
				bPendingRequest = true;
			}
			else if (Byte == CameraHello)
			{
				bWantsCamera = true;
			}
			else if (Byte == NavigationHello)
			{
				bSendsNavigation = true;
			}
			++Read;
		}
		HeldBytes.RemoveAt(0, Read, EAllowShrinking::No);
	}

	/** Orbits the camera about its pivot, then runs the editor's camera-moved path so a piloted actor follows. */
	static void OrbitViewportCamera(FLevelEditorViewportClient& ViewportClient, const FNavigationInput& Input)
	{
		// The mouse travel to angles, as FEditorViewportClient::ConvertMovementToOrbitDragRot turns it.
		const ULevelEditorViewportSettings* ViewportSettings = GetDefault<ULevelEditorViewportSettings>();
		const float Direction = ViewportSettings->bInvertOrbitYAxis ? -1.0f : 1.0f;
		const float Yaw = Input.A * ViewportSettings->MouseSensitivty;
		const float Pitch = Input.B * ViewportSettings->MouseSensitivty * Direction;

		const FVector Location = ViewportClient.GetViewLocation();
		const FRotator Rotation = ViewportClient.GetViewRotation();
		FVector Pivot = ViewportClient.GetLookAtLocation();
		FVector SelectionPivot;
		if (Input.C > 0.0f)
		{
			Pivot = Location + Rotation.Vector() * Input.C;
		}
		else if (ViewportSettings->bOrbitCameraAroundSelection && ViewportClient.GetPivotForOrbit(SelectionPivot))
		{
			Pivot = SelectionPivot;
		}

		FRotator NewRotation(Rotation.Pitch + Pitch, Rotation.Yaw + Yaw, Rotation.Roll);
		if (ViewportClient.ShouldLockPitch())
		{
			NewRotation.Pitch = FMath::Clamp(FRotator::NormalizeAxis(NewRotation.Pitch), -90.0 + UE_KINDA_SMALL_NUMBER, 90.0 - UE_KINDA_SMALL_NUMBER);
		}
		// The world rotation taking the old view to the new one, applied about the pivot to the camera and its look-at.
		const FQuat Delta = NewRotation.Quaternion() * Rotation.Quaternion().Inverse();
		const FVector LookAt = ViewportClient.GetLookAtLocation();
		ViewportClient.SetViewRotation(NewRotation);
		ViewportClient.SetViewLocation(Pivot + Delta.RotateVector(Location - Pivot));
		ViewportClient.SetLookAtLocation(Pivot + Delta.RotateVector(LookAt - Pivot));
		// A move of nothing that keeps the look-at (a dolly) runs the editor's camera-moved path alone.
		ViewportClient.MoveViewportCamera(FVector::ZeroVector, FRotator::ZeroRotator, true);
	}

	/** Moves ViewportClient's camera the way the editor's own mouse look, pan, dolly and flight do. */
	static void ApplyNavigation(FLevelEditorViewportClient& ViewportClient, const FNavigationInput& Input)
	{
		// Orbit mode makes the view location and rotation relative to the look-at; the editor turns it off for these too.
		ViewportClient.ToggleOrbitCamera(false);
		const ULevelEditorViewportSettings* ViewportSettings = GetDefault<ULevelEditorViewportSettings>();
		switch (Input.Op)
		{
		case ENavigationOp::Look:
		{
			// As FEditorViewportClient::ConvertMovementToDragRot turns a right-button drag.
			const float Direction = ViewportSettings->bInvertMouseLookYAxis ? -1.0f : 1.0f;
			const FRotator Rotation(Input.B * ViewportSettings->MouseSensitivty * Direction, Input.A * ViewportSettings->MouseSensitivty, 0.0f);
			ViewportClient.MoveViewportCamera(FVector::ZeroVector, Rotation);
			break;
		}
		case ENavigationOp::Pan:
		{
			// As FEditorViewportClient::ConvertMovementToDragRot turns a middle-button drag.
			const FRotator ViewRotation = ViewportClient.GetViewRotation();
			const bool bInvert = ViewportSettings->bInvertMiddleMousePan;
			FVector Drag;
			if (!ViewportSettings->bWorldSpaceVerticalPan)
			{
				Drag = FQuat(ViewRotation) * FVector(0.0f, Input.A, Input.B) * (bInvert ? -1.0f : 1.0f);
			}
			else
			{
				const float Direction = bInvert ? 1.0f : -1.0f;
				const double YawRadians = FMath::DegreesToRadians(ViewRotation.Yaw);
				Drag = FVector(Input.A * Direction * FMath::Sin(YawRadians), Input.A * -Direction * FMath::Cos(YawRadians), -Direction * Input.B);
			}
			ViewportClient.MoveViewportCamera(Drag * ViewportClient.GetCameraSpeed(), FRotator::ZeroRotator);
			break;
		}
		case ENavigationOp::Move:
		case ENavigationOp::Fly:
		{
			const FRotator ViewRotation = ViewportClient.GetViewRotation();
			const FRotationMatrix Axes(ViewRotation);
			const bool bFly = Input.Op == ENavigationOp::Fly;
			// Flight strafes on the horizontal and climbs on the world's Z, as the editor's left-and-right-button pan does,
			// whatever the camera's pitch and roll.
			const FVector Right = bFly ? FRotationMatrix(FRotator(0.0, ViewRotation.Yaw, 0.0)).GetScaledAxis(EAxis::Y) : Axes.GetScaledAxis(EAxis::Y);
			const FVector Up = bFly ? FVector::UpVector : Axes.GetScaledAxis(EAxis::Z);
			const FVector Drag = Axes.GetScaledAxis(EAxis::X) * Input.A + Right * Input.B + Up * Input.C;
			// Like the editor's wheel, a straight dolly keeps the look-at, so a later orbit keeps its pivot.
			const bool bDolly = Input.Op == ENavigationOp::Move && Input.B == 0.0f && Input.C == 0.0f;
			ViewportClient.MoveViewportCamera(Drag * ViewportClient.GetCameraSpeed(), FRotator::ZeroRotator, bDolly);
			break;
		}
		case ENavigationOp::Orbit:
			OrbitViewportCamera(ViewportClient, Input);
			break;
		case ENavigationOp::End:
			break;
		}
	}

	/** The property the editor names when a piloted actor moves with the camera. */
	static FProperty* GetPilotLocationProperty()
	{
		return FindFProperty<FProperty>(USceneComponent::StaticClass(), USceneComponent::GetRelativeLocationPropertyName());
	}

	/**
	 * The stream's listening socket on Endpoint. On Windows no other socket can share it: with the address reuse
	 * FTcpListener asks for by default, a second editor could listen on the same port, and a server would connect to
	 * either editor's stream and send its navigation there. Elsewhere it keeps that reuse, as before: there
	 * SO_REUSEADDR is what lets an editor relaunched after a crash bind over its old connections in TIME_WAIT, and
	 * FSocket sets SO_REUSEPORT along with it, so the port can still be shared on those platforms.
	 */
	static FSocket* CreateListenSocket(const FIPv4Endpoint& Endpoint, FString& OutError)
	{
		ISocketSubsystem* SocketSubsystem = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
		const TSharedRef<FInternetAddr> Address = Endpoint.ToInternetAddr();
		FSocket* Socket = SocketSubsystem->CreateSocket(NAME_Stream, TEXT("UnrealCanvasViewportStreamer listener"), Address->GetProtocolType());
		if (!Socket || !Socket->SetReuseAddr(!PLATFORM_WINDOWS) || !Socket->SetNonBlocking(true))
		{
			OutError = FString::Printf(TEXT("could not create a listening socket for port %d"), Endpoint.Port);
			if (Socket)
			{
				SocketSubsystem->DestroySocket(Socket);
			}
			return nullptr;
		}
		if (!Socket->Bind(*Address) || !Socket->Listen(8))
		{
			const ESocketErrors Error = SocketSubsystem->GetLastErrorCode();
			OutError = Error == SE_EADDRINUSE
				? FString::Printf(TEXT("port %d is in use (%s), most likely by another editor's viewport stream"),
					Endpoint.Port, SocketSubsystem->GetSocketError(Error))
				: FString::Printf(TEXT("could not listen on port %d (%s)"), Endpoint.Port, SocketSubsystem->GetSocketError(Error));
			SocketSubsystem->DestroySocket(Socket);
			return nullptr;
		}
		int32 SendBufferSize = 0;
		Socket->SetSendBufferSize(2 * 1024 * 1024, SendBufferSize);
		return Socket;
	}

	/** Closes a client's connection at once, with a reset rather than a FIN, so none of the port's connections waits
	 *  in TIME_WAIT and a restart can listen on the port again right away. */
	static void CloseClientSocket(FSocket* Socket)
	{
		Socket->SetLinger(true, 0);
		Socket->Close();
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Socket);
	}
}

FUnrealCanvasViewportStreamer& FUnrealCanvasViewportStreamer::Get()
{
	static FUnrealCanvasViewportStreamer Instance;
	return Instance;
}

FLevelEditorViewportClient* FUnrealCanvasViewportStreamer::PickPerspectiveViewportClient()
{
	if (FLevelEditorViewportClient* Active = GCurrentLevelEditingViewportClient;
		Active && Active->IsPerspective() && Active->Viewport)
	{
		return Active;
	}
	if (GEditor)
	{
		for (FLevelEditorViewportClient* VC : GEditor->GetLevelViewportClients())
		{
			if (VC && VC->IsPerspective() && VC->Viewport)
			{
				return VC;
			}
		}
	}
	return nullptr;
}

FUnrealCanvasViewportStreamer::~FUnrealCanvasViewportStreamer()
{
	Stop();
}

FString FUnrealCanvasViewportStreamer::GetSharedMemoryName() const
{
	return SharedOutput.IsValid() && SharedOutput->IsStarted() ? SharedOutput->GetUniqueName() : FString();
}

bool FUnrealCanvasViewportStreamer::Start(int32 Port, int32 Width, int32 Height, int32 InTargetFps, bool bColor, bool bDepth, bool bNormal, bool bStencil, bool bSharedMemory, bool bExactSize)
{
	if (bStreaming)
	{
		StopStreaming(!(bSharedMemory && bColor));
	}
	StartError.Reset();

	if (Port < 1 || Port > 65535)
	{
		StartError = FString::Printf(TEXT("%d is not a port number"), Port);
		UE_LOGF(LogUnrealCanvasBridge, Error, "[UnrealCanvasViewportStreamer] Invalid port %d", Port);
		if (SharedOutput.IsValid())
		{
			SharedOutput->Stop();
		}
		return false;
	}
	ServerPort = Port;
	TargetWidth = FMath::Clamp(Width, 64, 4096);
	TargetHeight = FMath::Clamp(Height, 64, 4096);
	TargetFps = FMath::Clamp(InTargetFps, 1, 120);
	// Nobody sees an offscreen editor's window, so the stream may size it.
	bSizesViewport = bExactSize && FSlateApplication::IsInitialized() && FSlateApplication::Get().IsRenderingOffScreen();
	ViewportSizeTarget = bSizesViewport ? FIntPoint(TargetWidth, TargetHeight) : FIntPoint::ZeroValue;
	SizingWindow = FIntPoint::ZeroValue;
	SizingViewport = FIntPoint::ZeroValue;
	SizingSteps = 0;
	SizingGaveUpAt.Reset();
	RefreshCameraSceneInfo();
	MinFrameInterval.store(1.0 / static_cast<double>(TargetFps), std::memory_order_relaxed);
	LastCaptureTime  = 0.0;
	AverageFrameMs = 0.0;
	LastTickSeconds = 0.0;
	EditorFrameRate.store(0.0f, std::memory_order_relaxed);
	LatestFrameId    = 0;
	LatestFrame.Reset(); // drop any frame from a prior session

	// Keep the engine ticking at full rate even when this window loses OS focus or the
	// user is interacting with editor menus/panels. Two layers of throttling to defeat:
	//   1. bThrottleCPUWhenNotForeground: editor sleeps render loop when unfocused
	//   2. Slate.bAllowThrottling:        slate throttles the world during UI interaction
	if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Slate.bAllowThrottling")))
	{
		bSavedSlateAllowThrottling = CVar->GetInt() != 0;
		CVar->Set(0, ECVF_SetByConsole);
		bThrottleSettingsModified = true;
	}
	if (UEditorPerformanceSettings* Settings = GetMutableDefault<UEditorPerformanceSettings>())
	{
		bSavedThrottleCPUWhenNotForeground       = Settings->bThrottleCPUWhenNotForeground != 0;
		bSavedSettingsAllowSlateThrottling              = Settings->bAllowSlateThrottling         != 0;
		Settings->bThrottleCPUWhenNotForeground  = 0;
		Settings->bAllowSlateThrottling          = 0;  // keep the config mirror in sync
		bThrottleSettingsModified = true;
	}

	// Engine main loop idles to ~1 Hz when this window isn't OS-foreground; distinct
	// gate from the Slate throttling above. Sink enforces 0 against mid-stream flips.
	if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("t.IdleWhenNotForeground")))
	{
		check(!IdleCVarSinkHandle.IsValid());
		SavedIdleWhenNotForeground = CVar->GetInt();
		bIdleSinkLoggedOnce.store(false, std::memory_order_relaxed);
		CVar->Set(0, ECVF_SetByConsole);
		bThrottleSettingsModified  = true;
		IdleCVarSinkHandle = CVar->OnChangedDelegate().AddLambda([this](IConsoleVariable* V)
		{
			// Guard stops re-entrant recursion: our Set below broadcasts OnChanged,
			// re-enters this lambda with GetInt()==0, returns without re-Setting.
			if (V->GetInt() != 0)
			{
				bool Expected = false;
				if (bIdleSinkLoggedOnce.compare_exchange_strong(Expected, true, std::memory_order_relaxed))
				{
					UE_LOGF(LogUnrealCanvasBridge, Display,
						"[UnrealCanvasViewportStreamer] Reverting t.IdleWhenNotForeground override (one-shot per stream).");
				}
				V->Set(0, ECVF_SetByConsole);
			}
		});
	}

	// Declared demands, not shared flags. r.CustomDepth follows from the Stencil gate.
	FSceneCaptureService& CaptureService = FSceneCaptureService::Get();
	using ECaptureGate = FSceneCaptureService::ECaptureGate;
	const auto Transport = FSceneCaptureService::ECaptureClient::Transport;
	CaptureService.SetClientGate(Transport, ECaptureGate::Color,      bColor);
	CaptureService.SetClientGate(Transport, ECaptureGate::Depth,      bDepth);
	CaptureService.SetClientGate(Transport, ECaptureGate::Normal,     bNormal);
	CaptureService.SetClientGate(Transport, ECaptureGate::Stencil,    bStencil);
	CaptureService.SetClientGate(Transport, ECaptureGate::StencilIds, bStencil);
	CaptureService.SetTargetDimensions(TargetWidth, TargetHeight);
	{
		// Clear a stale (possibly freed) FViewport* when no perspective viewport
		// qualifies, rather than leaving a previously-cached target set.
		FLevelEditorViewportClient* Chosen = PickPerspectiveViewportClient();
		CaptureService.SetTargetViewport(Chosen ? Chosen->Viewport : nullptr);
	}
	CaptureService.AddCaptureRef(FSceneCaptureService::ECaptureClient::Transport);
	// After the gates, so a pass enabled above cannot re-arm a stale readback behind us.
	CaptureService.RequestFreshCapture();

	const FIPv4Endpoint Endpoint(FIPv4Address(127, 0, 0, 1), static_cast<uint16>(ServerPort));
	ListenSocket = UE::UnrealCanvasBridge::ViewportStream::CreateListenSocket(Endpoint, StartError);
	if (ListenSocket)
	{
		// Poll interval, not a timeout: Stop() blocks the game thread for it (~0.8s at the 1s default).
		Listener = MakeUnique<FTcpListener>(*ListenSocket, FTimespan::FromMilliseconds(50));
		Listener->OnConnectionAccepted().BindRaw(this, &FUnrealCanvasViewportStreamer::OnClientConnected);
	}
	else
	{
		UE_LOGF(LogUnrealCanvasBridge, Error, "[UnrealCanvasViewportStreamer] Not streaming: %ls", *StartError);
		FSceneCaptureService::Get().ReleaseCaptureRef(FSceneCaptureService::ECaptureClient::Transport);
		// bStreaming is false here, so Stop() would early-return without restoring the overrides.
		RestoreThrottleSettings();
		if (SharedOutput.IsValid())
		{
			SharedOutput->Stop();
		}
		return false;
	}

	if (!TickerHandle.IsValid())
	{
		TickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateRaw(this, &FUnrealCanvasViewportStreamer::Tick), 0.0f);
	}

	bStreaming = true;

	if (bSharedMemory && bColor && FUnrealCanvasViewportSharedOutput::IsSupported())
	{
		if (!SharedOutput.IsValid())
		{
			SharedOutput = MakeShared<FUnrealCanvasViewportSharedOutput, ESPMode::ThreadSafe>();
		}
		SharedOutput->Start(FUnrealCanvasViewportSharedOutput::GetDefaultUniqueName());
	}

	// Launch last: GBufferCapture + Listener are live. FThread move-assign asserts
	// over a joinable handle, so join any stale one first.
	if (StreamWorker.IsJoinable())
	{
		bWorkerRun.store(false, std::memory_order_relaxed);
		StreamWorker.Join();
	}
	bWorkerRun.store(true, std::memory_order_relaxed);
	StreamWorker = FThread(TEXT("UnrealCanvasStreamWorker"), [this]() { StreamWorkerLoop(); });

	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasViewportStreamer] Started on port %d (%dx%d @ %d FPS, raw RGBA proto v%d)",
		ServerPort, TargetWidth, TargetHeight, TargetFps, (int)GUnrealCanvasViewportProtoVersion);
	return true;
}

void FUnrealCanvasViewportStreamer::Stop()
{
	StopStreaming(true);
}

bool FUnrealCanvasViewportStreamer::SetFrameRate(int32 Fps)
{
	check(IsInGameThread());
	if (!bStreaming)
	{
		return false;
	}
	TargetFps = FMath::Clamp(Fps, 1, 120);
	MinFrameInterval.store(1.0 / static_cast<double>(TargetFps), std::memory_order_relaxed);
	UE_LOGF(LogUnrealCanvasBridge, Verbose, "[UnrealCanvasViewportStreamer] Capturing %d frames a second.", TargetFps);
	return true;
}

void FUnrealCanvasViewportStreamer::StopStreaming(bool bStopSharing)
{
	if (!bStreaming)
	{
		return;
	}

	bStreaming = false;
	bSizesViewport = false;
	ViewportSizeTarget = FIntPoint::ZeroValue;

	// Stop first so the remaining poll overlaps the join below: ~FTcpListener joins the thread.
	if (Listener.IsValid())
	{
		Listener->Stop();
	}

	// Join before tearing down GBufferCapture / sockets the worker touches.
	// Worst-case latency: one loop pass (~1 ms) + an in-flight send (SendDeadlineSecs).
	bWorkerRun.store(false, std::memory_order_relaxed);
	if (StreamWorker.IsJoinable())
	{
		StreamWorker.Join();
	}

	// Restore realtime on the exact viewport we modified, if any, and only if it is
	// still registered with GEditor (guards against viewport destruction during streaming).
	// Skip GEditor access during engine exit — UObject may be half-destroyed.
	// Same hazard handled in RestoreThrottleSettings.
	if (ForcedRealtimeVC && GEditor && !IsEngineExitRequested())
	{
		const TArray<FLevelEditorViewportClient*>& VCs = GEditor->GetLevelViewportClients();
		if (VCs.Contains(ForcedRealtimeVC))
		{
			ForcedRealtimeVC->SetRealtime(false);
		}
		ForcedRealtimeVC = nullptr;
	}

	Listener.Reset();
	if (ListenSocket)
	{
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(ListenSocket);
		ListenSocket = nullptr;
	}

	{
		FScopeLock Lock(&ClientsMutex);
		for (FStreamClient& Client : Clients)
		{
			UE::UnrealCanvasBridge::ViewportStream::CloseClientSocket(Client.Socket);
		}
		Clients.Empty();
		ClientCount.store(0, std::memory_order_relaxed);
	}

	{
		FScopeLock Lock(&NavigationMutex);
		PendingNavigation.Empty();
	}
	if (IsEngineExitRequested())
	{
		bNavigating = false;
		NavigationPilot.Reset();
	}
	else
	{
		EndNavigation();
	}

	RestoreThrottleSettings();

	if (SharedOutput.IsValid() && bStopSharing)
	{
		SharedOutput->Stop();
	}

	{
		FSceneCaptureService& CaptureService = FSceneCaptureService::Get();
		CaptureService.ReleaseCaptureRef(FSceneCaptureService::ECaptureClient::Transport);
	}

	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}

	UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasViewportStreamer] Stopped.");
}

void FUnrealCanvasViewportStreamer::RestoreThrottleSettings()
{
	// Restore background throttling now that streaming is done.
	if (bThrottleSettingsModified)
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("Slate.bAllowThrottling")))
		{
			CVar->Set(bSavedSlateAllowThrottling ? 1 : 0, ECVF_SetByConsole);
		}
		// GetMutableDefault during engine exit faults: the CDO has been GC'd
		// and the recreate path hits a half-destroyed UClass. Settings will be
		// re-read from .ini on next launch anyway, so skipping is benign.
		if (!IsEngineExitRequested())
		{
			if (UEditorPerformanceSettings* Settings = GetMutableDefault<UEditorPerformanceSettings>())
			{
				Settings->bThrottleCPUWhenNotForeground = bSavedThrottleCPUWhenNotForeground ? 1 : 0;
				Settings->bAllowSlateThrottling         = bSavedSettingsAllowSlateThrottling        ? 1 : 0;
			}
		}
		// Detach sink before restore so our handler doesn't re-fire on the Set.
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("t.IdleWhenNotForeground")))
		{
			if (IdleCVarSinkHandle.IsValid())
			{
				CVar->OnChangedDelegate().Remove(IdleCVarSinkHandle);
				IdleCVarSinkHandle.Reset();
			}
			CVar->Set(SavedIdleWhenNotForeground, ECVF_SetByConsole);
		}
		bThrottleSettingsModified = false;
	}

}

bool FUnrealCanvasViewportStreamer::OnClientConnected(FSocket* ClientSocket, const FIPv4Endpoint& Endpoint)
{
	if (!ClientSocket)
	{
		return false;
	}

	ClientSocket->SetNonBlocking(true);
	ClientSocket->SetNoDelay(true);

	FStreamClient Client;
	Client.Socket = ClientSocket;
	FScopeLock Lock(&ClientsMutex);
	Clients.Add(MoveTemp(Client));
	ClientCount.fetch_add(1, std::memory_order_relaxed);
	UE_LOGF(LogUnrealCanvasBridge, Verbose, "[UnrealCanvasViewportStreamer] Client connected from %ls (total: %d)",
		*Endpoint.ToString(), Clients.Num());
	return true;
}

bool FUnrealCanvasViewportStreamer::Tick(float DeltaTime)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::ViewportStreamer::Tick);
	if (!bStreaming)
	{
		return false;
	}

	// Game-thread responsibility is ONLY the realtime-viewport poke (UObject /
	// editor access). Frame capture (readback destripe) and client servicing run
	// on the stream worker — see StreamWorkerLoop.
	//
	// Ensure the perspective viewport renders continuously so SVE hooks fire on
	// every engine tick without a forced Draw() call. A forced Draw() of a viewport
	// the editor also draws caused a full synchronous re-render on top of the normal
	// Slate render, doubling GPU load and stalling the game thread, so only one the
	// editor skips is drawn here (UpdateHiddenViewport).
	// Re-selected each tick, so it follows whichever viewport the user clicks.
	// Clear a stale (possibly freed) FViewport* when nothing qualifies rather than
	// leaving a previously-cached target set.
	FLevelEditorViewportClient* Chosen = PickPerspectiveViewportClient();
	FSceneCaptureService::Get().SetTargetViewport(Chosen ? Chosen->Viewport : nullptr);

	// The core ticker ticks once an engine frame.
	const double Now = FPlatformTime::Seconds();
	if (LastTickSeconds > 0.0)
	{
		AverageFrameMs = UE::UnrealCanvasBridge::ViewportStream::NextAverageFrameMs(AverageFrameMs, (Now - LastTickSeconds) * 1000.0);
		EditorFrameRate.store(AverageFrameMs > 0.0 ? static_cast<float>(1000.0 / AverageFrameMs) : 0.0f, std::memory_order_relaxed);
	}
	LastTickSeconds = Now;

	if (Chosen)
	{
		// Only enable realtime if it wasn't already on; record the exact
		// viewport pointer so Stop() restores only that one.
		if (!ForcedRealtimeVC && !Chosen->IsRealtime())
		{
			Chosen->SetRealtime(true);
			ForcedRealtimeVC = Chosen;
		}
	}

	ApplyPendingNavigation(Chosen);
	UpdateViewportSize(Chosen);
	if (Chosen)
	{
		UpdateHiddenViewport(*Chosen, DeltaTime, Now);
	}

	if (SharedOutput.IsValid())
	{
		SharedOutput->Tick();
	}

	RefreshCameraSceneInfo();

	return true;
}

void FUnrealCanvasViewportStreamer::UpdateHiddenViewport(FLevelEditorViewportClient& ViewportClient, float DeltaTime, double NowSeconds)
{
	// The editor ticks and draws only the viewports a user can see (UEditorEngine::Tick), so one behind another tab,
	// such as Unreal Canvas docked over the level editor, or in a minimized or offscreen editor sends no frames.
	if (!GEditor)
	{
		return;
	}
	const bool bAllWindowsHidden = !FApp::HasFocus() && GEditor->AreAllWindowsHidden();
	const bool bEditorDraws = ViewportClient.IsVisible() && (!bAllWindowsHidden || ViewportClient.WantsDrawWhenAppIsHidden());
	if (bEditorDraws == bDrawingHiddenViewport)
	{
		bDrawingHiddenViewport = !bEditorDraws;
		UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasViewportStreamer] %s", bDrawingHiddenViewport
			? "The editor is not drawing the streamed viewport, so the stream draws it."
			: "The editor draws the streamed viewport again.");
	}
	if (bEditorDraws)
	{
		return;
	}

	{
		// The tick is what makes a viewport piloting an actor follow it.
		FScopedConditionalWorldSwitcher WorldSwitcher(&ViewportClient);
		ViewportClient.Tick(DeltaTime);
	}

	const double FrameInterval = MinFrameInterval.load(std::memory_order_relaxed);
	// A frame rate raised since the last draw brings the next draw forward, rather than it waiting out the old interval.
	NextHiddenDrawSeconds = FMath::Min(NextHiddenDrawSeconds, NowSeconds + FrameInterval);
	if (NowSeconds >= NextHiddenDrawSeconds)
	{
		// Due times step from the last one, not from this tick, or a tick that lands a little early at the editor's
		// own frame rate would skip a frame.
		NextHiddenDrawSeconds = FMath::Max(NextHiddenDrawSeconds + FrameInterval, NowSeconds);
		GEditor->UpdateSingleViewportClient(&ViewportClient, /*bInAllowNonRealtimeViewportToDraw*/ true, /*bLinkedOrthoMovement*/ false);
	}
}

void FUnrealCanvasViewportStreamer::UpdateViewportSize(FLevelEditorViewportClient* ViewportClient)
{
	using namespace UE::UnrealCanvasBridge::ViewportStream;

	if (!bSizesViewport || !ViewportClient || !ViewportClient->Viewport)
	{
		return;
	}
	const TSharedPtr<SEditorViewport> ViewportWidget = ViewportClient->GetEditorViewportWidget();
	const TSharedPtr<SWindow> Window = ViewportWidget.IsValid() ? FSlateApplication::Get().FindWidgetWindow(ViewportWidget.ToSharedRef()) : nullptr;
	if (!Window.IsValid())
	{
		return;
	}

	const FIntPoint ViewportSize = ViewportClient->Viewport->GetSizeXY();
	if (ViewportSize == ViewportSizeTarget)
	{
		if (SizingSteps > 0)
		{
			UE_LOGF(LogUnrealCanvasBridge, Log, "[UnrealCanvasViewportStreamer] The viewport is %dx%d, the stream's size.", ViewportSize.X, ViewportSize.Y);
		}
		SizingSteps = 0;
		SizingWindow = FIntPoint::ZeroValue;
		SizingViewport = FIntPoint::ZeroValue;
		SizingGaveUpAt.Reset();
		return;
	}
	if (SizingGaveUpAt.IsSet() && ViewportSize == SizingGaveUpAt.GetValue())
	{
		return;
	}
	// A resize reaches the viewport through layout a frame or two later.
	const double Now = FPlatformTime::Seconds();
	if (SizingSteps > 0 && ViewportSize == SizingViewport && Now - SizingStepTime < SizingStepSeconds)
	{
		return;
	}
	if (SizingSteps >= MaxSizingSteps)
	{
		UE_LOGF(LogUnrealCanvasBridge, Warning, "[UnrealCanvasViewportStreamer] Could not size the viewport to %dx%d; it stays %dx%d.",
			ViewportSizeTarget.X, ViewportSizeTarget.Y, ViewportSize.X, ViewportSize.Y);
		SizingGaveUpAt = ViewportSize;
		SizingSteps = 0;
		SizingWindow = FIntPoint::ZeroValue;
		SizingViewport = FIntPoint::ZeroValue;
		return;
	}

	const FVector2D WindowExtent = FVector2D(Window->GetSizeInScreen());
	const FIntPoint WindowSize(FMath::RoundToInt32(WindowExtent.X), FMath::RoundToInt32(WindowExtent.Y));
	const FIntPoint NextSize(
		NextWindowExtent(ViewportSizeTarget.X, WindowSize.X, ViewportSize.X, SizingWindow.X, SizingViewport.X),
		NextWindowExtent(ViewportSizeTarget.Y, WindowSize.Y, ViewportSize.Y, SizingWindow.Y, SizingViewport.Y));
	SizingWindow = WindowSize;
	SizingViewport = ViewportSize;
	SizingStepTime = Now;
	++SizingSteps;
	Window->ReshapeWindow(Window->GetPositionInScreen(), FVector2f(NextSize));
}

void FUnrealCanvasViewportStreamer::ApplyPendingNavigation(FLevelEditorViewportClient* ViewportClient)
{
	using namespace UE::UnrealCanvasBridge::ViewportStream;

	TArray<FNavigationInput> Inputs;
	{
		FScopeLock Lock(&NavigationMutex);
		Inputs = MoveTemp(PendingNavigation);
	}

	const double Now = FPlatformTime::Seconds();
	bool bMoved = false;
	for (const FNavigationInput& Input : Inputs)
	{
		if (Input.Op == ENavigationOp::End)
		{
			EndNavigation();
			continue;
		}
		if (!ViewportClient || !ViewportClient->IsPerspective())
		{
			continue;
		}
		BeginNavigation(*ViewportClient);
		ApplyNavigation(*ViewportClient, Input);
		LastNavigationTime = Now;
		bMoved = true;
	}

	if (bMoved && ViewportClient)
	{
		ViewportClient->Invalidate();
	}
	else if (bNavigating && Now - LastNavigationTime > NavigationIdleSeconds)
	{
		EndNavigation();
	}
}

void FUnrealCanvasViewportStreamer::BeginNavigation(FLevelEditorViewportClient& ViewportClient)
{
	if (bNavigating)
	{
		return;
	}
	bNavigating = true;
	NavigationPilot = ViewportClient.GetActiveActorLock();

	// As FLevelEditorViewportClient::BeginCameraMovement does for a piloted actor.
	AActor* Pilot = NavigationPilot.Get();
	if (Pilot && GEditor)
	{
		GEditor->BroadcastBeginCameraMovement(*Pilot);
		if (FProperty* LocationProperty = UE::UnrealCanvasBridge::ViewportStream::GetPilotLocationProperty())
		{
			FEditPropertyChain PropertyChain;
			PropertyChain.AddHead(LocationProperty);
			FCoreUObjectDelegates::OnPreObjectPropertyChanged.Broadcast(Pilot, PropertyChain);
		}
	}
}

void FUnrealCanvasViewportStreamer::EndNavigation()
{
	if (!bNavigating)
	{
		return;
	}
	bNavigating = false;
	AActor* Pilot = NavigationPilot.Get();
	NavigationPilot.Reset();

	// As FLevelEditorViewportClient::EndCameraMovement does for a piloted actor.
	if (Pilot && GEditor)
	{
		GEditor->BroadcastEndCameraMovement(*Pilot);
		if (FProperty* LocationProperty = UE::UnrealCanvasBridge::ViewportStream::GetPilotLocationProperty())
		{
			FPropertyChangedEvent PropertyChangedEvent(LocationProperty, EPropertyChangeType::ValueSet);
			FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Pilot, PropertyChangedEvent);
		}
	}
}

void FUnrealCanvasViewportStreamer::StreamWorkerLoop()
{
	while (bWorkerRun.load(std::memory_order_relaxed))
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::StreamWorker);

		const double Now = FPlatformTime::Seconds();
		if ((Now - LastCaptureTime) >= MinFrameInterval.load(std::memory_order_relaxed))
		{
			// No client → skip capture; the SVE stays registered (cheap, preserves cached state).
			if (ClientCount.load(std::memory_order_relaxed) > 0)
			{
				CaptureAndEncode();
			}
			LastCaptureTime = Now;
		}

		ServiceClients();
		FPlatformProcess::SleepNoStats(0.001f); // ~1 ms; idle passes are cheap recv polls
	}
}

void FUnrealCanvasViewportStreamer::SetStencilColorMap(const TArray<FUnrealCanvasStencilColorEntry>& InColorMap)
{
	FSceneCaptureService::Get().SetStencilColorMap(InColorMap);
}

void FUnrealCanvasViewportStreamer::SetCaptureAnnotations(bool bEnable)
{
	FSceneCaptureService::Get().SetCaptureAnnotations(bEnable);
}

void FUnrealCanvasViewportStreamer::SetShowAnnotationsInViewport(bool bEnable)
{
	FSceneCaptureService::Get().SetShowAnnotationsInViewport(bEnable);
}

void FUnrealCanvasViewportStreamer::SetAnnotationRenderMode(bool bFill, float EdgeThickness)
{
	if (IConsoleVariable* CV = IConsoleManager::Get().FindConsoleVariable(TEXT("r.UnrealCanvas.Annotation.Fill")))
	{
		CV->Set(bFill ? 1 : 0, ECVF_SetByCode);
	}
	if (IConsoleVariable* CV = IConsoleManager::Get().FindConsoleVariable(TEXT("r.UnrealCanvas.Annotation.EdgeThickness")))
	{
		CV->Set(FMath::Max(0.0f, EdgeThickness), ECVF_SetByCode);
	}
}

void FUnrealCanvasViewportStreamer::GetAnnotationJson(TArray<uint8>& OutJson)
{
	FSceneCaptureService::Get().GetAnnotationJson(OutJson);
}

void FUnrealCanvasViewportStreamer::SetDepthRange(float InNearCm, float InFarCm)
{
	FSceneCaptureService::Get().SetDepthRange(FMath::Max(0.0f, InNearCm), FMath::Max(0.0f, InFarCm));
}

void FUnrealCanvasViewportStreamer::SetDepthEncoding(uint8 InEncoding)
{
	FSceneCaptureService::Get().SetDepthEncoding(InEncoding);
}

void FUnrealCanvasViewportStreamer::SetCaptureStage(uint8 InStage)
{
	FSceneCaptureService::Get().SetCaptureStage(static_cast<EUnrealCanvasCaptureStage>(FMath::Clamp<uint8>(InStage, 0, 2)));
}

/** The fixed fields of the camera block payload v1 (layout in UnrealCanvasViewportStreamer.h). */
static void AppendCameraPayload(const FUnrealCanvasViewCamera& Camera, TArray<uint8>& OutPayload)
{
	static_assert(PLATFORM_LITTLE_ENDIAN, "The viewport wire is little-endian");
	const double Fields[] =
	{
		Camera.Location.X, Camera.Location.Y, Camera.Location.Z,
		Camera.Rotation.Pitch, Camera.Rotation.Yaw, Camera.Rotation.Roll,
		Camera.HorizontalFovDegrees,
	};
	const uint8 Projection = Camera.bOrthographic ? 1 : 0;
	OutPayload.Append(reinterpret_cast<const uint8*>(Fields), sizeof(Fields));
	OutPayload.Add(Projection);
	OutPayload.Append(reinterpret_cast<const uint8*>(&Camera.OrthoWidth), sizeof(Camera.OrthoWidth));
}

/** The camera block's view size, after its strings: u32 width, u32 height. */
static void AppendCameraViewSize(const FUnrealCanvasViewCamera& Camera, TArray<uint8>& OutPayload)
{
	const uint32 Size[] = {static_cast<uint32>(FMath::Max(0, Camera.ViewSize.X)), static_cast<uint32>(FMath::Max(0, Camera.ViewSize.Y))};
	OutPayload.Append(reinterpret_cast<const uint8*>(Size), sizeof(Size));
}

/** The camera block's editor frame rate, after the view size: f32. */
static void AppendCameraEditorFrameRate(float FramesPerSecond, TArray<uint8>& OutPayload)
{
	const float Value = FMath::IsFinite(FramesPerSecond) ? FMath::Max(0.0f, FramesPerSecond) : 0.0f;
	OutPayload.Append(reinterpret_cast<const uint8*>(&Value), sizeof(Value));
}

static constexpr int32 MaxCameraStringBytes = 1024;

/** Appends a camera block string as [len:u16][utf8]; one longer than MaxCameraStringBytes goes out empty. */
static void AppendCameraString(FName Value, TArray<uint8>& OutPayload)
{
	const FString Text = Value.IsNone() ? FString() : Value.ToString();
	const FTCHARToUTF8 Utf8(*Text);
	const uint16 Length = static_cast<uint16>(Utf8.Length() <= MaxCameraStringBytes ? Utf8.Length() : 0);
	OutPayload.Append(reinterpret_cast<const uint8*>(&Length), sizeof(Length));
	OutPayload.Append(reinterpret_cast<const uint8*>(Utf8.Get()), Length);
}

void FUnrealCanvasViewportStreamer::RefreshCameraSceneInfo()
{
	const UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	const FName Level = EditorWorld ? EditorWorld->GetPackage()->GetFName() : NAME_None;
	// The menu entry ("METAL_ES3_1_IOS IOS_High"), which SetPreviewPlatform takes back; the bare platform name does not.
	const FName Platform = UEditorSubsystemBlueprintLibrary::GetPreviewPlatformName();
	if (bCameraSceneInfoSet && Level == CameraSceneLevel && Platform == CameraScenePlatform)
	{
		return;
	}

	TArray<uint8> Encoded;
	AppendCameraString(Level, Encoded);
	AppendCameraString(Platform, Encoded);
	{
		FScopeLock Lock(&CameraSceneInfoMutex);
		CameraSceneInfo = MoveTemp(Encoded);
	}
	CameraSceneLevel = Level;
	CameraScenePlatform = Platform;
	bCameraSceneInfoSet = true;
}

bool FUnrealCanvasViewportStreamer::CaptureAndEncode()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::CaptureAndEncode);

	ISceneCaptureFrameSource& FrameSource = FSceneCaptureService::Get();
	if (!FrameSource.IsCaptureActive())
	{
		return false;
	}

	// Acquire a recycled frame (InitializePoolable cleared its buffers, kept capacity)
	// and destripe each pass directly into it — no per-frame allocation. Empty aux
	// arrays are fine: clients gate each pass on Num() > 0. Color is captured async
	// via the post-PP / tonemap / final hook; TryConsumeColor returns false on the
	// first cycle (no readback ready), and the frame returns to the pool as this ref
	// drops on early return.
	TSharedRef<FStreamFrame, ESPMode::ThreadSafe> Frame = FramePool.AcquireShared();
	if (!FrameSource.TryConsumeColor(Frame->Color, Frame->ColorW, Frame->ColorH, TargetWidth, TargetHeight))
	{
		return false;
	}
	// TMediaObjectPool runs InitializePoolable only on frames it allocates, not on the ones it hands out again.
	Frame->CameraPayload.Reset();
	// Small enough to make for every frame; ServiceClients sends it only to clients that sent the camera hello.
	FUnrealCanvasViewCamera Camera;
	if (FrameSource.TryGetConsumedColorCamera(Camera))
	{
		AppendCameraPayload(Camera, Frame->CameraPayload);
		{
			FScopeLock Lock(&CameraSceneInfoMutex);
			Frame->CameraPayload.Append(CameraSceneInfo);
		}
		AppendCameraViewSize(Camera, Frame->CameraPayload);
		AppendCameraEditorFrameRate(EditorFrameRate.load(std::memory_order_relaxed), Frame->CameraPayload);
	}
	FrameSource.TryConsumeDepth(Frame->Depth, Frame->DepthW, Frame->DepthH);
	FrameSource.TryConsumeNormal(Frame->Normal, Frame->NormalW, Frame->NormalH);
	FrameSource.TryConsumeMatte(Frame->Matte, Frame->MatteW, Frame->MatteH);
	FrameSource.TryConsumeAnnotation(Frame->Annotation, Frame->AnnotationW, Frame->AnnotationH);

	FrameSource.GetAnnotationJson(Frame->AnnotationJson);

	// Swap the new frame in. frame_id increments once per frame that reaches the wire.
	{
		FScopeLock Lock(&FrameMutex);
		Frame->FrameId = ++LatestFrameId;
		LatestFrame = Frame;
	}

	return true;
}

// Maximum time (seconds) to stall waiting for a non-blocking socket to drain.
// If a client hasn't accepted data within this window it is considered stuck and dropped.
static constexpr double SendDeadlineSecs = 0.1;

static bool SendBytes(FSocket* Sock, const uint8* Data, int32 Len)
{
	int32 TotalSent = 0;
	const double Deadline = FPlatformTime::Seconds() + SendDeadlineSecs;
	while (TotalSent < Len)
	{
		int32 Sent = 0;
		const bool bOk = Sock->Send(Data + TotalSent, Len - TotalSent, Sent);

		if (bOk && Sent > 0)
		{
			TotalSent += Sent;
			continue;
		}

		// Two back-pressure cases on non-blocking sockets:
		//   !bOk + SE_EWOULDBLOCK  — OS returned WSAEWOULDBLOCK; send buffer full.
		//   bOk  + Sent == 0       — Send reported success but wrote nothing; same root cause.
		// Retry both up to the deadline; any other error is fatal.
		const bool bWouldBlock = !bOk &&
			(ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->GetLastErrorCode() == SE_EWOULDBLOCK);
		if ((bWouldBlock || (bOk && Sent == 0)) && FPlatformTime::Seconds() < Deadline)
		{
			FPlatformProcess::SleepNoStats(0.0f); // yield while buffer drains
			continue;
		}
		return false;
	}
	return true;
}

// ── Helper: send a uint32 in little-endian order ─────────────────────────────

static bool SendU32(FSocket* Sock, uint32 Value)
{
	uint8 Buf[4];
	FMemory::Memcpy(Buf, &Value, 4);
	return SendBytes(Sock, Buf, 4);
}

void FUnrealCanvasViewportStreamer::ServiceClients()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::ServiceClients);
	using namespace UE::UnrealCanvasBridge::ViewportStream;

	// Lock order ClientsMutex -> FrameMutex and ClientsMutex -> NavigationMutex (no inversion). FrameMutex
	// is released before the send; ClientsMutex held across it only delays new connects.
	FScopeLock Lock(&ClientsMutex);

	TArray<FNavigationInput> NavigationInputs;
	for (int32 i = Clients.Num() - 1; i >= 0; --i)
	{
		FStreamClient& Client = Clients[i];

		// Read on every pass, even while a request waits, so navigation input applies at once rather than at the
		// next frame. FClientRequests holds a request that arrives while one waits, which keeps the Rust client's
		// request from being consumed and dropped while no frame is ready.
		uint8 Received[512];
		int32 BytesRead = 0;
		const int32 FreeBytes = Client.Requests.GetFreeBytes();
		if (FreeBytes > 0)
		{
			if (!Client.Socket->Recv(Received, FMath::Min<int32>(FreeBytes, UE_ARRAY_COUNT(Received)), BytesRead, ESocketReceiveFlags::None))
			{
				CloseClientSocket(Client.Socket);
				Clients.RemoveAt(i);
				ClientCount.fetch_sub(1, std::memory_order_relaxed);
				continue;
			}
		}
		Client.Requests.Receive(MakeArrayView(Received, BytesRead), NavigationInputs);

		if (!Client.Requests.HasPendingRequest())
		{
			if (BytesRead == 0 && Client.Socket->GetConnectionState() == ESocketConnectionState::SCS_NotConnected)
			{
				CloseClientSocket(Client.Socket);
				Clients.RemoveAt(i);
				ClientCount.fetch_sub(1, std::memory_order_relaxed);
			}
			continue;
		}

		// Take the latest frame out of the cache under the lock, then send UNLOCKED:
		// a slow/back-pressured send can't block the next capture. The frame is
		// immutable + ref-counted, so it stays valid for the whole send.
		TSharedPtr<FStreamFrame, ESPMode::ThreadSafe> Frame;
		{
			FScopeLock FrameLock(&FrameMutex);
			Frame = LatestFrame;
		}
		if (!Frame.IsValid() || Frame->Color.Num() == 0)
		{
			continue; // no frame yet — hold the pending request
		}

		// Frame-ID skip: hold the request until a new frame (long-poll); caps sends
		// at the capture rate and stops duplicate pulls. See header for the rationale.
		if (Client.bHasSentFrame && Client.LastSentFrameId == Frame->FrameId)
		{
			continue;
		}

		Client.Requests.ClearPendingRequest();
		Client.LastSentFrameId = Frame->FrameId;
		Client.bHasSentFrame   = true;

		bool bOk = true;

		// Wire header: proto byte (0x02 = raw-RGBA), proto_version, frame_id.
		const uint8 ProtoByte    = 0x02;
		const uint8 ProtoVersion = GUnrealCanvasViewportProtoVersion;
		bOk = bOk && SendBytes(Client.Socket, &ProtoByte, 1);
		bOk = bOk && SendBytes(Client.Socket, &ProtoVersion, 1);
		bOk = bOk && SendU32(Client.Socket, Frame->FrameId);

		// Color RGBA header + data
		bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->ColorW));
		bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->ColorH));
		bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->Color.Num()));
		bOk = bOk && SendBytes(Client.Socket, Frame->Color.GetData(), Frame->Color.Num());

		// Flags byte: bit0(0x01)=has_depth, bit1(0x02)=has_normal, bit2(0x04)=has_matte,
		// bit4(0x10)=has_annotation, bit5(0x20)=has_annotation_json, bit6(0x40)=has_camera (per client),
		// bit7(0x80)=navigation accepted (per client, no block)
		// (bit3/0x08 was masked_color, no longer emitted)
		const bool bHasDepth       = (Frame->Depth.Num() > 0);
		const bool bHasNormal      = (Frame->Normal.Num() > 0);
		const bool bHasMatte       = (Frame->Matte.Num() > 0);
		const bool bHasAnnotation  = (Frame->Annotation.Num() > 0);
		const bool bHasAnnotationJson = (Frame->AnnotationJson.Num() > 0);
		const bool bHasCamera      = Client.Requests.WantsCamera() && (Frame->CameraPayload.Num() > 0);
		const uint8 Flags = (bHasDepth          ? 0x01 : 0x00)
		                  | (bHasNormal         ? 0x02 : 0x00)
		                  | (bHasMatte          ? 0x04 : 0x00)
		                  | (bHasAnnotation     ? 0x10 : 0x00)
		                  | (bHasAnnotationJson ? 0x20 : 0x00)
		                  | (bHasCamera         ? 0x40 : 0x00)
		                  | (Client.Requests.SendsNavigation() ? NavigationAcceptedFlag : 0x00);
		bOk = bOk && SendBytes(Client.Socket, &Flags, 1);

		if (bOk && bHasDepth)
		{
			bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->DepthW));
			bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->DepthH));
			bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->Depth.Num()));
			bOk = bOk && SendBytes(Client.Socket, Frame->Depth.GetData(), Frame->Depth.Num());
		}

		if (bOk && bHasNormal)
		{
			bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->NormalW));
			bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->NormalH));
			bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->Normal.Num()));
			bOk = bOk && SendBytes(Client.Socket, Frame->Normal.GetData(), Frame->Normal.Num());
		}

		if (bOk && bHasMatte)
		{
			bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->MatteW));
			bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->MatteH));
			bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->Matte.Num()));
			bOk = bOk && SendBytes(Client.Socket, Frame->Matte.GetData(), Frame->Matte.Num());
		}

		if (bOk && bHasAnnotation)
		{
			bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->AnnotationW));
			bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->AnnotationH));
			bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->Annotation.Num()));
			bOk = bOk && SendBytes(Client.Socket, Frame->Annotation.GetData(), Frame->Annotation.Num());
		}

		if (bOk && bHasAnnotationJson)
		{
			bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->AnnotationJson.Num()));
			bOk = bOk && SendBytes(Client.Socket, Frame->AnnotationJson.GetData(), Frame->AnnotationJson.Num());
		}

		if (bOk && bHasCamera)
		{
			bOk = bOk && SendU32(Client.Socket, static_cast<uint32>(Frame->CameraPayload.Num()));
			bOk = bOk && SendBytes(Client.Socket, Frame->CameraPayload.GetData(), Frame->CameraPayload.Num());
		}

		if (!bOk)
		{
			CloseClientSocket(Client.Socket);
			Clients.RemoveAt(i);
			ClientCount.fetch_sub(1, std::memory_order_relaxed);
		}
	}

	if (NavigationInputs.Num() > 0)
	{
		FScopeLock NavigationLock(&NavigationMutex);
		const int32 Room = FMath::Max(0, MaxPendingNavigation - PendingNavigation.Num());
		PendingNavigation.Append(NavigationInputs.GetData(), FMath::Min(Room, NavigationInputs.Num()));
	}
}
