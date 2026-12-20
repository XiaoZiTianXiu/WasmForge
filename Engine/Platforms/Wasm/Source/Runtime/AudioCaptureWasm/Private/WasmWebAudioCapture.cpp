// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WasmWebAudioCapture.h"
#include "AudioCaptureCoreLog.h"
#include "Containers/StringConv.h"
#include "Math/UnrealMathUtility.h"
#include "Templates/Function.h"

#include <atomic>
#include <emscripten/emscripten.h>
#include <emscripten/proxying.h>
#include <emscripten/threading.h>

extern "C"
{
	int wasm_audiocapture_is_available();
	void wasm_audiocapture_warm_devices();
	int wasm_audiocapture_fill_devices(double CtxPtr);
	int wasm_audiocapture_get_sample_rate();
	int wasm_audiocapture_get_supported_features();
	int wasm_audiocapture_open_stream(
		double DeviceIdPtr,
		int RequestedSampleRate,
		int NumChannels,
		int bAEC,
		int bNS,
		int bAGC,
		double RingOffset,
		double StateOffset,
		int RingFrames,
		int MaxChannels,
		int Generation);
	void wasm_audiocapture_apply_constraints(int bAEC, int bNS, int bAGC);
	void wasm_audiocapture_set_capturing(int bCapture);
	void wasm_audiocapture_close_stream(int Generation);
}

namespace
{
	FWasmCaptureBuffer GCaptureBuffer;

	std::atomic<int32> GGeneration{0};
	std::atomic<bool> GStreamOpen{false};
	std::atomic<bool> GWantCapture{false};
	std::atomic<bool> GStreamReady{false};
	std::atomic<int32> GCachedSampleRate{48000};

	std::atomic<bool> GFeatureAEC{false};
	std::atomic<bool> GFeatureNS{false};
	std::atomic<bool> GFeatureAGC{false};

	struct FDeviceFillContext
	{
		TArray<Audio::FCaptureDeviceInfo>* OutDevices = nullptr;
		int32 SampleRate = 48000;
		TArray<ANSICHAR> PendingIdUtf8;
		TArray<ANSICHAR> PendingLabelUtf8;
	};

	double AddressOf(const void* Pointer)
	{
		return static_cast<double>(reinterpret_cast<UPTRINT>(Pointer));
	}

	TArray<ANSICHAR> ToUtf8(const FString& Text)
	{
		FTCHARToUTF8 Converted(*Text, Text.Len());
		TArray<ANSICHAR> Result;
		Result.Reserve(Converted.Length() + 1);
		Result.Append(Converted.Get(), Converted.Length());
		Result.Add('\0');
		return Result;
	}

	void RunSyncOnBrowserThread(void (*Func)(void*), void* Arg)
	{
		if (emscripten_is_main_runtime_thread())
		{
			Func(Arg);
			return;
		}
		emscripten_proxy_sync(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), Func, Arg);
	}

	void RunAsyncOnBrowserThread(TUniqueFunction<void()>&& Task)
	{
		if (emscripten_is_main_runtime_thread())
		{
			Task();
			return;
		}
		using FTask = TUniqueFunction<void()>;
		FTask* HeapTask = new FTask(MoveTemp(Task));
		if (!emscripten_proxy_async(emscripten_proxy_get_system_queue(), emscripten_main_runtime_thread_id(), [](void* Arg)
		{
			FTask* Run = static_cast<FTask*>(Arg);
			(*Run)();
			delete Run;
		}, HeapTask))
		{
			delete HeapTask;
		}
	}
}

extern "C" EMSCRIPTEN_KEEPALIVE double WasmAudioCapture_AllocDeviceField(double CtxPtr, int FieldKind, int ByteLength)
{
	FDeviceFillContext* Ctx = reinterpret_cast<FDeviceFillContext*>(static_cast<UPTRINT>(CtxPtr));
	if (!Ctx || ByteLength < 0)
	{
		return -1.0;
	}

	TArray<ANSICHAR>& Target = (FieldKind == 0) ? Ctx->PendingIdUtf8 : Ctx->PendingLabelUtf8;
	Target.SetNumUninitialized(ByteLength + 1);
	Target[ByteLength] = '\0';
	return AddressOf(Target.GetData());
}

extern "C" EMSCRIPTEN_KEEPALIVE void WasmAudioCapture_CommitDevice(double CtxPtr)
{
	FDeviceFillContext* Ctx = reinterpret_cast<FDeviceFillContext*>(static_cast<UPTRINT>(CtxPtr));
	if (!Ctx || !Ctx->OutDevices)
	{
		return;
	}

	const FUTF8ToTCHAR IdConv(Ctx->PendingIdUtf8.GetData(), FMath::Max(0, Ctx->PendingIdUtf8.Num() - 1));
	const FUTF8ToTCHAR LabelConv(Ctx->PendingLabelUtf8.GetData(), FMath::Max(0, Ctx->PendingLabelUtf8.Num() - 1));

	FString DeviceId = FString::ConstructFromPtrSize(IdConv.Get(), IdConv.Length());
	FString DeviceName = FString::ConstructFromPtrSize(LabelConv.Get(), LabelConv.Length());
	const int32 Index = Ctx->OutDevices->Num();

	if (DeviceId.IsEmpty())
	{
		DeviceId = (Index == 0) ? TEXT("default") : FString::Printf(TEXT("browser_mic_%d"), Index);
	}
	if (DeviceName.IsEmpty())
	{
		DeviceName = (Index == 0 || DeviceId == TEXT("default"))
			? TEXT("Default Browser Microphone")
			: FString::Printf(TEXT("Browser Microphone %d"), Index + 1);
	}

	Audio::FCaptureDeviceInfo& Info = Ctx->OutDevices->AddDefaulted_GetRef();
	Info.DeviceId = MoveTemp(DeviceId);
	Info.DeviceName = MoveTemp(DeviceName);
	Info.InputChannels = 1;
	Info.PreferredSampleRate = Ctx->SampleRate > 0 ? Ctx->SampleRate : 48000;
	Info.bSupportsHardwareAEC = true;

	Ctx->PendingIdUtf8.Reset();
	Ctx->PendingLabelUtf8.Reset();
}

extern "C" EMSCRIPTEN_KEEPALIVE void WasmAudioCapture_OnContextState(int Running)
{
	GCaptureBuffer.SetContextRunning(Running != 0);
}

extern "C" EMSCRIPTEN_KEEPALIVE void WasmAudioCapture_OnStreamReady(int Generation, int Success)
{
	if (!Success)
	{
		GStreamReady.store(false, std::memory_order_release);
		return;
	}
	if (GStreamOpen.load(std::memory_order_acquire) && Generation == GGeneration.load(std::memory_order_acquire))
	{
		GStreamReady.store(true, std::memory_order_release);
	}
}

FWasmCaptureBuffer& WasmWebAudioCapture::Buffer()
{
	return GCaptureBuffer;
}

void WasmWebAudioCapture::WarmDevices()
{
	RunAsyncOnBrowserThread([]()
	{
		wasm_audiocapture_warm_devices();
	});
}

bool WasmWebAudioCapture::IsCaptureSupported()
{
	int32 Supported = 0;
	struct FQuery
	{
		int32* OutSupported;
	} Query{&Supported};

	RunSyncOnBrowserThread([](void* Arg)
	{
		FQuery* Q = static_cast<FQuery*>(Arg);
		*Q->OutSupported = wasm_audiocapture_is_available();
	}, &Query);

	return Supported != 0;
}

bool WasmWebAudioCapture::GetInputDevices(TArray<Audio::FCaptureDeviceInfo>& OutDevices)
{
	OutDevices.Reset();

	struct FQuery
	{
		TArray<Audio::FCaptureDeviceInfo>* Devices;
		bool bAvailable = false;
	} Query{&OutDevices};

	RunSyncOnBrowserThread([](void* Arg)
	{
		FQuery* Q = static_cast<FQuery*>(Arg);
		if (!wasm_audiocapture_is_available())
		{
			Q->bAvailable = false;
			return;
		}
		int32 ContextRate = wasm_audiocapture_get_sample_rate();
		if (ContextRate > 0)
		{
			GCachedSampleRate.store(ContextRate, std::memory_order_release);
		}
		else
		{
			ContextRate = GCachedSampleRate.load(std::memory_order_acquire);
		}
		FDeviceFillContext Ctx;
		Ctx.OutDevices = Q->Devices;
		Ctx.SampleRate = ContextRate;
		Q->bAvailable = wasm_audiocapture_fill_devices(AddressOf(&Ctx)) != 0;
	}, &Query);

	return Query.bAvailable && OutDevices.Num() > 0;
}

int32 WasmWebAudioCapture::GetSampleRate()
{
	int32 Rate = GCachedSampleRate.load(std::memory_order_acquire);
	struct FQuery
	{
		int32* OutRate;
	} Query{&Rate};

	RunSyncOnBrowserThread([](void* Arg)
	{
		FQuery* Q = static_cast<FQuery*>(Arg);
		const int32 LiveRate = wasm_audiocapture_get_sample_rate();
		if (LiveRate > 0)
		{
			*Q->OutRate = LiveRate;
			GCachedSampleRate.store(LiveRate, std::memory_order_release);
		}
	}, &Query);

	return Rate > 0 ? Rate : 48000;
}

bool WasmWebAudioCapture::IsHardwareFeatureSupported(Audio::EHardwareInputFeature FeatureType)
{
	int32 Mask = 0;
	struct FQuery
	{
		int32* OutMask;
	} Query{&Mask};

	RunSyncOnBrowserThread([](void* Arg)
	{
		FQuery* Q = static_cast<FQuery*>(Arg);
		*Q->OutMask = wasm_audiocapture_get_supported_features();
	}, &Query);

	switch (FeatureType)
	{
	case Audio::EHardwareInputFeature::EchoCancellation:
		return (Mask & 1) != 0;
	case Audio::EHardwareInputFeature::NoiseSuppression:
		return (Mask & 2) != 0;
	case Audio::EHardwareInputFeature::AutomaticGainControl:
		return (Mask & 4) != 0;
	default:
		return false;
	}
}

void WasmWebAudioCapture::SetHardwareFeatureEnabled(Audio::EHardwareInputFeature FeatureType, bool bEnabled)
{
	switch (FeatureType)
	{
	case Audio::EHardwareInputFeature::EchoCancellation:
		GFeatureAEC.store(bEnabled, std::memory_order_release);
		break;
	case Audio::EHardwareInputFeature::NoiseSuppression:
		GFeatureNS.store(bEnabled, std::memory_order_release);
		break;
	case Audio::EHardwareInputFeature::AutomaticGainControl:
		GFeatureAGC.store(bEnabled, std::memory_order_release);
		break;
	default:
		return;
	}

	const bool bAEC = GFeatureAEC.load(std::memory_order_acquire);
	const bool bNS = GFeatureNS.load(std::memory_order_acquire);
	const bool bAGC = GFeatureAGC.load(std::memory_order_acquire);
	RunAsyncOnBrowserThread([bAEC, bNS, bAGC]()
	{
		wasm_audiocapture_apply_constraints(bAEC ? 1 : 0, bNS ? 1 : 0, bAGC ? 1 : 0);
	});
}

bool WasmWebAudioCapture::OpenStream(const FOpenParams& Params, int32& OutActualSampleRate, int32& OutActualChannels)
{
	CloseStream();

	const int32 Generation = GGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
	const int32 Channels = FMath::Clamp(Params.NumChannels > 0 ? Params.NumChannels : 1, 1, static_cast<int32>(FWasmCaptureBuffer::MaxChannels));

	GFeatureAEC.store(Params.bEchoCancellation, std::memory_order_release);
	GFeatureNS.store(Params.bNoiseSuppression, std::memory_order_release);
	GFeatureAGC.store(Params.bAutomaticGainControl, std::memory_order_release);
	GStreamReady.store(false, std::memory_order_release);
	GWantCapture.store(false, std::memory_order_release);

	GCaptureBuffer.ResetForGeneration(Generation, static_cast<uint32_t>(Channels), Params.RequestedSampleRate > 0 ? static_cast<uint32_t>(Params.RequestedSampleRate) : 48000u);

	TArray<ANSICHAR> DeviceIdUtf8 = ToUtf8(Params.DeviceId);

	struct FOpenSyncState
	{
		const TArray<ANSICHAR>* DeviceIdUtf8;
		int32 RequestedSampleRate;
		int32 Channels;
		int32 Generation;
		bool bAEC;
		bool bNS;
		bool bAGC;
		double RingOffset;
		double StateOffset;
		int32 ActualSampleRate = 0;
	} SyncState{
		&DeviceIdUtf8,
		Params.RequestedSampleRate,
		Channels,
		Generation,
		Params.bEchoCancellation,
		Params.bNoiseSuppression,
		Params.bAutomaticGainControl,
		AddressOf(GCaptureBuffer.Samples),
		AddressOf(GCaptureBuffer.State)
	};

	RunSyncOnBrowserThread([](void* Arg)
	{
		FOpenSyncState* State = static_cast<FOpenSyncState*>(Arg);
		if (!wasm_audiocapture_is_available())
		{
			State->ActualSampleRate = 0;
			return;
		}

		GStreamOpen.store(true, std::memory_order_release);
		const int32 ActualRate = wasm_audiocapture_open_stream(
			AddressOf(State->DeviceIdUtf8->GetData()),
			State->RequestedSampleRate,
			State->Channels,
			State->bAEC ? 1 : 0,
			State->bNS ? 1 : 0,
			State->bAGC ? 1 : 0,
			State->RingOffset,
			State->StateOffset,
			static_cast<int>(FWasmCaptureBuffer::Capacity),
			static_cast<int>(FWasmCaptureBuffer::MaxChannels),
			State->Generation);

		if (ActualRate <= 0)
		{
			GStreamOpen.store(false, std::memory_order_release);
			State->ActualSampleRate = 0;
			return;
		}

		State->ActualSampleRate = ActualRate;
		GCachedSampleRate.store(ActualRate, std::memory_order_release);
		GCaptureBuffer.SetSampleRate(static_cast<uint32_t>(ActualRate));
	}, &SyncState);

	if (SyncState.ActualSampleRate <= 0)
	{
		UE_LOG(LogAudioCaptureCore, Warning, TEXT("WasmWebAudioCapture: Web Audio AudioWorklet or MediaDevices.getUserMedia unavailable."));
		return false;
	}

	OutActualSampleRate = SyncState.ActualSampleRate;
	OutActualChannels = Channels;
	return true;
}

void WasmWebAudioCapture::SetCapturing(bool bCapture)
{
	GWantCapture.store(bCapture, std::memory_order_release);
	if (bCapture)
	{
		GCaptureBuffer.FlushConsumer();
		GCaptureBuffer.SetRunState(1);
	}
	else if (GStreamOpen.load(std::memory_order_acquire))
	{
		GCaptureBuffer.SetRunState(0);
	}

	RunAsyncOnBrowserThread([bCapture]()
	{
		wasm_audiocapture_set_capturing(bCapture ? 1 : 0);
	});
}

void WasmWebAudioCapture::CloseStream()
{
	const int32 ClosedGen = GGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
	GWantCapture.store(false, std::memory_order_release);
	GStreamOpen.store(false, std::memory_order_release);
	GStreamReady.store(false, std::memory_order_release);

	// Signal any active AudioWorkletProcessor to terminate cleanly before disconnecting on browser thread.
	GCaptureBuffer.SetRunState(2);
	GCaptureBuffer.SetGeneration(ClosedGen);
	GCaptureBuffer.FlushConsumer();

	RunSyncOnBrowserThread([](void* Arg)
	{
		const int32 Gen = static_cast<int32>(reinterpret_cast<intptr_t>(Arg));
		wasm_audiocapture_close_stream(Gen);
	}, reinterpret_cast<void*>(static_cast<intptr_t>(ClosedGen)));
}
