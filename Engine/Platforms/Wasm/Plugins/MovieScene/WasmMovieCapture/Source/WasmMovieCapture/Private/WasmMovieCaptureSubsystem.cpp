// Copyright Epic Games, Inc. All Rights Reserved.

#include "WasmMovieCaptureSubsystem.h"

#include "AudioDevice.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "ISubmixBufferListener.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "Misc/App.h"
#include "Misc/ScopeLock.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Rendering/SlateRenderer.h"
#include "RenderingThread.h"
#include "Serialization/JsonSerializer.h"
#include "WebGPURHI.h"
#include "Widgets/SWindow.h"

#if PLATFORM_WASM
#include <emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

extern "C"
{
	int wasm_moviecapture_is_supported();
	void wasm_moviecapture_open_session(em_proxying_ctx* Ctx, double ConfigJsonPtr, double ResultPtr);
	void wasm_moviecapture_get_last_error(double OutPtr, int Capacity);
	int wasm_moviecapture_submit_frame(int SessionId, double DevicePtr, double QueuePtr, double TexturePtr, double FrameIndex);
	int wasm_moviecapture_submit_audio(int SessionId, double FloatPtr, int NumFrames, int Channels, int SampleRate, double TimestampUs);
	int wasm_moviecapture_get_queue_depth(int SessionId);
	void wasm_moviecapture_wait_backpressure(em_proxying_ctx* Ctx, int SessionId);
	int wasm_moviecapture_finish(int SessionId);
	int wasm_moviecapture_poll_status(int SessionId, double OutJsonPtr, int Capacity);
	void wasm_moviecapture_abort(int SessionId);
}
#endif

DEFINE_LOG_CATEGORY_STATIC(LogWasmMovieCapture, Log, All);

namespace
{
	constexpr int32 GMovieCaptureMaxEncodeQueueDepth = 4;

	double AddressOf(const void* Ptr)
	{
		return static_cast<double>(reinterpret_cast<UPTRINT>(Ptr));
	}

	TArray<ANSICHAR> ToUtf8Buffer(const FString& Text)
	{
		FTCHARToUTF8 Conv(*Text, Text.Len());
		TArray<ANSICHAR> Out;
		Out.Reserve(Conv.Length() + 1);
		Out.Append(Conv.Get(), Conv.Length());
		Out.Add('\0');
		return Out;
	}
}

class UWasmMovieCaptureSubsystem::FSubmixTapListener final : public ISubmixBufferListener
{
public:
	explicit FSubmixTapListener(int32 InSampleRate, int32 InTargetChannels = 2)
		: SampleRate(InSampleRate > 0 ? InSampleRate : 48000)
		, TargetChannels(FMath::Clamp(InTargetChannels, 1, 2))
	{
	}

	virtual void OnNewSubmixBuffer(const USoundSubmix* OwningSubmix, float* AudioData, int32 NumSamples, int32 NumChannels, const int32 InSampleRate, double AudioClock) override
	{
		if (!bActive.load(std::memory_order_acquire) || !AudioData || NumSamples <= 0 || NumChannels <= 0)
		{
			return;
		}
		FScopeLock Lock(&Mutex);
		if (InSampleRate > 0)
		{
			SampleRate = InSampleRate;
		}

		const int32 NumFrames = NumSamples / NumChannels;
		const int32 MaxQueuedSamples = SampleRate * TargetChannels * 4;
		if (PendingSamples.Num() + NumFrames * TargetChannels > MaxQueuedSamples)
		{
			const int32 Excess = (PendingSamples.Num() + NumFrames * TargetChannels) - MaxQueuedSamples;
			PendingSamples.RemoveAt(0, FMath::Min(Excess, PendingSamples.Num()), EAllowShrinking::No);
		}

		if (NumChannels == TargetChannels)
		{
			PendingSamples.Append(AudioData, NumFrames * TargetChannels);
		}
		else if (TargetChannels == 2 && NumChannels == 1)
		{
			const int32 Base = PendingSamples.AddUninitialized(NumFrames * 2);
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				const float Sample = AudioData[FrameIndex];
				PendingSamples[Base + FrameIndex * 2] = Sample;
				PendingSamples[Base + FrameIndex * 2 + 1] = Sample;
			}
		}
		else
		{
			const int32 Base = PendingSamples.AddUninitialized(NumFrames * TargetChannels);
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				for (int32 Ch = 0; Ch < TargetChannels; ++Ch)
				{
					PendingSamples[Base + FrameIndex * TargetChannels + Ch] = AudioData[FrameIndex * NumChannels + FMath::Min(Ch, NumChannels - 1)];
				}
			}
		}
	}

	virtual bool IsRenderingAudio() const override { return bActive.load(std::memory_order_acquire); }

	virtual const FString& GetListenerName() const override
	{
		static const FString Name(TEXT("WasmMovieCapture"));
		return Name;
	}

	void SetActive(bool bInActive) { bActive.store(bInActive, std::memory_order_release); }

	void PopFrameSlice(int32 Fps, TArray<float>& OutSlice, int32& OutChannels, int32& OutSampleRate)
	{
		FScopeLock Lock(&Mutex);
		OutChannels = TargetChannels;
		OutSampleRate = SampleRate;
		const double ExactFrames = static_cast<double>(SampleRate) / static_cast<double>(FMath::Max(1, Fps)) + FrameRemainder;
		const int32 TakeFrames = FMath::Max(1, FMath::FloorToInt(ExactFrames));
		FrameRemainder = ExactFrames - static_cast<double>(TakeFrames);
		const int32 NeededSamples = TakeFrames * TargetChannels;
		OutSlice.SetNumZeroed(NeededSamples);
		const int32 Available = FMath::Min(NeededSamples, PendingSamples.Num());
		if (Available > 0)
		{
			FMemory::Memcpy(OutSlice.GetData(), PendingSamples.GetData(), Available * sizeof(float));
			PendingSamples.RemoveAt(0, Available, EAllowShrinking::No);
		}
	}

private:
	FCriticalSection Mutex;
	TArray<float> PendingSamples;
	int32 SampleRate = 48000;
	int32 TargetChannels = 2;
	double FrameRemainder = 0.0;
	std::atomic<bool> bActive{ false };
};

void UWasmMovieCaptureSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
}

void UWasmMovieCaptureSubsystem::Deinitialize()
{
	CleanupResources(true);
	Super::Deinitialize();
}

bool UWasmMovieCaptureSubsystem::IsSupported()
{
#if PLATFORM_WASM
	return wasm_moviecapture_is_supported() != 0 &&
		GDynamicRHI != nullptr &&
		UE::WebGPU::GetNativeDeviceHandle() != nullptr &&
		UE::WebGPU::GetNativeQueueHandle() != nullptr;
#else
	return false;
#endif
}

bool UWasmMovieCaptureSubsystem::StartCapture(const FWasmMovieCaptureSettings& Settings)
{
	check(IsInGameThread());

	if (bCapturing || bFinalizing)
	{
		OnCaptureError.Broadcast(TEXT("Movie capture is already active or finalizing."));
		return false;
	}

#if !PLATFORM_WASM
	OnCaptureError.Broadcast(TEXT("WasmMovieCapture is only supported on Wasm builds."));
	return false;
#else
	if (!IsSupported())
	{
		OnCaptureError.Broadcast(TEXT("WebCodecs VideoEncoder / WebGPU is unavailable in this browser."));
		return false;
	}

	if (emscripten_is_main_runtime_thread())
	{
		OnCaptureError.Broadcast(TEXT("WasmMovieCapture requires PROXY_TO_PTHREAD worker GameThread."));
		return false;
	}

	UWorld* World = GetWorld();
	UGameViewportClient* ViewportClient = World ? World->GetGameViewport() : nullptr;
	TSharedPtr<SWindow> GameWindow = ViewportClient ? ViewportClient->GetWindow() : nullptr;
	if (!GameWindow.IsValid() || !FSlateApplication::IsInitialized() || !FSlateApplication::Get().GetRenderer())
	{
		OnCaptureError.Broadcast(TEXT("Game viewport window or Slate renderer unavailable."));
		return false;
	}

	const int32 ClampedW = FMath::Clamp(Settings.Width, 16, 4096) & ~1;
	const int32 ClampedH = FMath::Clamp(Settings.Height, 16, 4096) & ~1;
	const int32 ClampedFps = FMath::Clamp(Settings.Fps, 1, 120);
	const int32 KeyInterval = FMath::Max(1, Settings.KeyframeIntervalFrames);

	int32 AudioSampleRate = 48000;
	if (Settings.bCaptureAudio && World)
	{
		if (FAudioDeviceHandle AudioDevice = World->GetAudioDevice())
		{
			const float DevRate = AudioDevice->GetSampleRate();
			if (DevRate > 0.0f)
			{
				AudioSampleRate = FMath::RoundToInt(DevRate);
			}
		}
	}

	const FString ContainerStr = (Settings.Container == EWasmMovieCaptureContainer::WebM) ? TEXT("webm") : TEXT("mp4");
	FString EffectiveCodec = Settings.Codec.TrimStartAndEnd();
	if (EffectiveCodec.IsEmpty() || (Settings.Container == EWasmMovieCaptureContainer::WebM && EffectiveCodec.StartsWith(TEXT("avc1"))))
	{
		EffectiveCodec = (Settings.Container == EWasmMovieCaptureContainer::WebM) ? TEXT("vp09.00.10.08") : TEXT("avc1.640028");
	}

	auto ConfigObj = MakeShared<FJsonObject>();
	ConfigObj->SetNumberField(TEXT("width"), ClampedW);
	ConfigObj->SetNumberField(TEXT("height"), ClampedH);
	ConfigObj->SetNumberField(TEXT("fps"), ClampedFps);
	ConfigObj->SetNumberField(TEXT("bitrateMbps"), FMath::Max(0.25f, Settings.BitrateMbps));
	ConfigObj->SetStringField(TEXT("container"), ContainerStr);
	ConfigObj->SetStringField(TEXT("codec"), EffectiveCodec);
	ConfigObj->SetNumberField(TEXT("keyframeInterval"), KeyInterval);
	ConfigObj->SetBoolField(TEXT("captureAudio"), Settings.bCaptureAudio);
	ConfigObj->SetBoolField(TEXT("useSaveFilePicker"), Settings.bUseSaveFilePicker);
	ConfigObj->SetStringField(TEXT("suggestedName"), Settings.SuggestedFileName.IsEmpty() ? TEXT("Capture") : Settings.SuggestedFileName);
	ConfigObj->SetNumberField(TEXT("sampleRate"), AudioSampleRate);
	ConfigObj->SetNumberField(TEXT("channels"), 2);

	FString ConfigJsonStr;
	FJsonSerializer::Serialize(ConfigObj, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&ConfigJsonStr));
	TArray<ANSICHAR> ConfigJsonUtf8 = ToUtf8Buffer(ConfigJsonStr);

	int32 OpenResult[4] = {};
	{
		emscripten::ProxyingQueue Queue;
		const double CfgPtr = AddressOf(ConfigJsonUtf8.GetData());
		const double ResPtr = AddressOf(OpenResult);
		Queue.proxySyncWithCtx(emscripten_main_runtime_thread_id(), [CfgPtr, ResPtr](auto Ctx)
		{
			wasm_moviecapture_open_session(Ctx.ctx, CfgPtr, ResPtr);
		});
	}

	if (OpenResult[0] <= 0)
	{
		char ErrBuf[512] = {};
		wasm_moviecapture_get_last_error(AddressOf(ErrBuf), UE_ARRAY_COUNT(ErrBuf));
		const FString ErrMsg = ErrBuf[0] ? UTF8_TO_TCHAR(ErrBuf) : TEXT("Failed to initialize movie capture session.");
		OnCaptureError.Broadcast(ErrMsg);
		return false;
	}

	ActiveSessionId = OpenResult[0];
	ActiveFps = ClampedFps;
	TargetFrameLimit = (Settings.DurationSeconds > 0.0f) ? FMath::Max<int64>(1, FMath::RoundToInt64(Settings.DurationSeconds * ClampedFps)) : 0;
	SharedCaptureActive = MakeShared<std::atomic<bool>, ESPMode::ThreadSafe>(true);
	SharedCapturedFrameCount = MakeShared<std::atomic<int64>, ESPMode::ThreadSafe>(0);
	SharedNextFrameIndex = MakeShared<std::atomic<int64>, ESPMode::ThreadSafe>(0);
	bCapturing = true;
	bFinalizing = false;

	ApplyOfflineTimestep(ClampedFps);

	if (Settings.bCaptureAudio && World)
	{
		if (FAudioDeviceHandle AudioDevice = World->GetAudioDevice())
		{
			SubmixListener = MakeShared<FSubmixTapListener, ESPMode::ThreadSafe>(AudioSampleRate, 2);
			SubmixListener->SetActive(true);
			AudioDevice->RegisterSubmixBufferListener(SubmixListener.ToSharedRef(), AudioDevice->GetMainSubmixObject());
		}
	}

	FRHIViewport* TargetViewportRHI = static_cast<FRHIViewport*>(FSlateApplication::Get().GetRenderer()->GetViewportResource(*GameWindow));

	const int32 SessionId = ActiveSessionId;
	const int32 Fps = ActiveFps;
	const int64 FrameLimit = TargetFrameLimit;
	TSharedPtr<std::atomic<bool>, ESPMode::ThreadSafe> ActiveFlag = SharedCaptureActive;
	TSharedPtr<std::atomic<int64>, ESPMode::ThreadSafe> CapturedCountPtr = SharedCapturedFrameCount;
	TSharedPtr<std::atomic<int64>, ESPMode::ThreadSafe> NextIdxPtr = SharedNextFrameIndex;
	TSharedPtr<FSubmixTapListener, ESPMode::ThreadSafe> AudioTap = SubmixListener;

	// Fires on the WebGPU executor thread (browser main thread on Wasm) right after each frame's commands are submitted.
	UE::WebGPU::SetPostPresentCallback(
		[SessionId, Fps, FrameLimit, TargetViewportRHI, ActiveFlag, CapturedCountPtr, NextIdxPtr, AudioTap](
			FRHIViewport* Viewport, void* NativeOffscreenTexture, uint32 Width, uint32 Height)
		{
			if (!ActiveFlag.IsValid() || !ActiveFlag->load(std::memory_order_acquire))
			{
				return;
			}
			if (TargetViewportRHI != nullptr && Viewport != TargetViewportRHI)
			{
				return;
			}
			if (!NativeOffscreenTexture || Width == 0 || Height == 0)
			{
				return;
			}

			void* DevicePtr = UE::WebGPU::GetNativeDeviceHandle();
			void* QueuePtr = UE::WebGPU::GetNativeQueueHandle();
			if (!DevicePtr || !QueuePtr)
			{
				return;
			}

			const int64 FrameIdx = NextIdxPtr->fetch_add(1, std::memory_order_acq_rel);
			if (FrameLimit > 0 && FrameIdx >= FrameLimit)
			{
				return;
			}

			if (wasm_moviecapture_submit_frame(
				SessionId,
				AddressOf(DevicePtr),
				AddressOf(QueuePtr),
				AddressOf(NativeOffscreenTexture),
				static_cast<double>(FrameIdx)))
			{
				if (CapturedCountPtr.IsValid())
				{
					CapturedCountPtr->fetch_add(1, std::memory_order_relaxed);
				}
			}

			if (AudioTap.IsValid())
			{
				TArray<float> AudioSlice;
				int32 AudioChannels = 2;
				int32 AudioSampleRate = 48000;
				AudioTap->PopFrameSlice(Fps, AudioSlice, AudioChannels, AudioSampleRate);
				if (AudioSlice.Num() > 0 && AudioChannels > 0 && AudioSampleRate > 0)
				{
					const int32 NumAudioFrames = AudioSlice.Num() / AudioChannels;
					const double AudioTsUs = static_cast<double>(FrameIdx) * (1000000.0 / static_cast<double>(FMath::Max(1, Fps)));
					wasm_moviecapture_submit_audio(
						SessionId,
						AddressOf(AudioSlice.GetData()),
						NumAudioFrames,
						AudioChannels,
						AudioSampleRate,
						AudioTsUs);
				}
			}
		});

	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UWasmMovieCaptureSubsystem::HandleGameThreadTick));

	if (Settings.LevelSequence && World)
	{
		FMovieSceneSequencePlaybackSettings PlaySettings;
		PlaySettings.bAutoPlay = false;
		PlaySettings.bPauseAtEnd = true;
		ALevelSequenceActor* SeqActor = nullptr;
		if (ULevelSequencePlayer* Player = ULevelSequencePlayer::CreateLevelSequencePlayer(World, Settings.LevelSequence, PlaySettings, SeqActor))
		{
			ActiveSequencePlayer = Player;
			ActiveSequenceActor = SeqActor;
			Player->OnFinished.AddDynamic(this, &UWasmMovieCaptureSubsystem::HandleSequenceFinished);
			Player->Play();
		}
	}

	UE_LOG(LogWasmMovieCapture, Log, TEXT("Started WasmMovieCapture session %d (%dx%d @ %d fps, %s, %s)"),
		ActiveSessionId, ClampedW, ClampedH, ClampedFps, *ContainerStr, *EffectiveCodec);
	return true;
#endif
}

void UWasmMovieCaptureSubsystem::StopCapture()
{
	check(IsInGameThread());
	if (!bCapturing)
	{
		return;
	}
	bCapturing = false;

	if (SharedCaptureActive.IsValid())
	{
		SharedCaptureActive->store(false, std::memory_order_release);
	}

	UE::WebGPU::SetPostPresentCallback(nullptr);

	if (SubmixListener.IsValid())
	{
		SubmixListener->SetActive(false);
		if (UWorld* World = GetWorld())
		{
			if (FAudioDeviceHandle AudioDevice = World->GetAudioDevice())
			{
				AudioDevice->UnregisterSubmixBufferListener(SubmixListener.ToSharedRef(), AudioDevice->GetMainSubmixObject());
			}
		}
		SubmixListener.Reset();
	}

	if (ULevelSequencePlayer* Player = ActiveSequencePlayer.Get())
	{
		Player->OnFinished.RemoveDynamic(this, &UWasmMovieCaptureSubsystem::HandleSequenceFinished);
		Player->Stop();
		ActiveSequencePlayer.Reset();
	}
	if (ALevelSequenceActor* SeqActor = ActiveSequenceActor.Get())
	{
		SeqActor->Destroy();
		ActiveSequenceActor.Reset();
	}

	RestoreTimestep();

	// Ensure all previously submitted frame presents finish on both render and WebGPU executor threads before flushing encoders.
	FlushRenderingCommands();
	UE::WebGPU::RunOnExecutorAndWait([]() {});

#if PLATFORM_WASM
	if (ActiveSessionId > 0)
	{
		bFinalizing = true;
		wasm_moviecapture_finish(ActiveSessionId);
	}
#endif
}

void UWasmMovieCaptureSubsystem::HandleSequenceFinished()
{
	StopCapture();
}

bool UWasmMovieCaptureSubsystem::HandleGameThreadTick(float DeltaTime)
{
	if (bCapturing && TargetFrameLimit > 0 && SharedNextFrameIndex.IsValid() && SharedNextFrameIndex->load(std::memory_order_acquire) >= TargetFrameLimit)
	{
		StopCapture();
	}

#if PLATFORM_WASM
	if (bCapturing && ActiveSessionId > 0 && !emscripten_is_main_runtime_thread())
	{
		if (wasm_moviecapture_get_queue_depth(ActiveSessionId) > GMovieCaptureMaxEncodeQueueDepth)
		{
			emscripten::ProxyingQueue Queue;
			const int32 SessionId = ActiveSessionId;
			Queue.proxySyncWithCtx(emscripten_main_runtime_thread_id(), [SessionId](auto Ctx)
			{
				wasm_moviecapture_wait_backpressure(Ctx.ctx, SessionId);
			});
		}
	}

	if (bFinalizing && ActiveSessionId > 0)
	{
		char JsonBuf[2048] = {};
		if (wasm_moviecapture_poll_status(ActiveSessionId, AddressOf(JsonBuf), UE_ARRAY_COUNT(JsonBuf)))
		{
			TSharedPtr<FJsonObject> StatusObj;
			if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(UTF8_TO_TCHAR(JsonBuf)), StatusObj) && StatusObj.IsValid())
			{
				bool bDone = false;
				StatusObj->TryGetBoolField(TEXT("completed"), bDone);
				if (bDone)
				{
					FString ErrorMsg, FileName;
					double TotalFramesNum = 0.0;
					StatusObj->TryGetStringField(TEXT("error"), ErrorMsg);
					StatusObj->TryGetStringField(TEXT("fileName"), FileName);
					StatusObj->TryGetNumberField(TEXT("totalFrames"), TotalFramesNum);

					const int64 TotalFrames = FMath::Max<int64>(static_cast<int64>(TotalFramesNum), GetCapturedFrameCount());
					bFinalizing = false;
					ActiveSessionId = 0;
					TickerHandle.Reset();

					if (!ErrorMsg.IsEmpty())
					{
						OnCaptureError.Broadcast(ErrorMsg);
					}
					else
					{
						OnCaptureCompleted.Broadcast(TotalFrames, FileName);
					}
					return false;
				}
			}
		}
	}
#endif

	if (!(bCapturing || bFinalizing))
	{
		TickerHandle.Reset();
		return false;
	}
	return true;
}

void UWasmMovieCaptureSubsystem::ApplyOfflineTimestep(int32 TargetFps)
{
	bSavedFixedTimeStep = FApp::UseFixedTimeStep();
	SavedFixedDeltaTime = FApp::GetFixedDeltaTime();
	FApp::SetUseFixedTimeStep(true);
	FApp::SetFixedDeltaTime(1.0 / static_cast<double>(FMath::Max(1, TargetFps)));
	UE::WebGPU::SetOfflineCaptureNoRAF(true);
}

void UWasmMovieCaptureSubsystem::RestoreTimestep()
{
	FApp::SetUseFixedTimeStep(bSavedFixedTimeStep);
	FApp::SetFixedDeltaTime(SavedFixedDeltaTime);
	UE::WebGPU::SetOfflineCaptureNoRAF(false);
}

void UWasmMovieCaptureSubsystem::CleanupResources(bool bAbortSession)
{
	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}
	if (bCapturing)
	{
		StopCapture();
	}
	else if (bFinalizing)
	{
		UE::WebGPU::SetPostPresentCallback(nullptr);
		RestoreTimestep();
	}
#if PLATFORM_WASM
	if (bAbortSession && ActiveSessionId > 0)
	{
		wasm_moviecapture_abort(ActiveSessionId);
		ActiveSessionId = 0;
	}
#endif
	bFinalizing = false;
}
