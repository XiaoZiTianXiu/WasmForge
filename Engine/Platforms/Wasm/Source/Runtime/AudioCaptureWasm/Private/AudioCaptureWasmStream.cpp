// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioCaptureWasmStream.h"
#include "AudioCaptureCoreLog.h"
#include "WasmWebAudioCapture.h"
#include "HAL/PlatformProcess.h"
#include "Math/UnrealMathUtility.h"

namespace Audio
{
	FAudioCaptureWasmStream::FAudioCaptureWasmStream()
	{
		SampleRate = WasmWebAudioCapture::GetSampleRate();
		CaptureEvent = FPlatformProcess::GetSynchEventFromPool(false);
	}

	FAudioCaptureWasmStream::~FAudioCaptureWasmStream()
	{
		CloseStream();
		if (CaptureEvent)
		{
			FPlatformProcess::ReturnSynchEventToPool(CaptureEvent);
			CaptureEvent = nullptr;
		}
	}

	bool FAudioCaptureWasmStream::GetCaptureDeviceInfo(FCaptureDeviceInfo& OutInfo, int32 DeviceIndex)
	{
		TArray<FCaptureDeviceInfo> Devices;
		if (!WasmWebAudioCapture::GetInputDevices(Devices) || Devices.IsEmpty())
		{
			return false;
		}

		if (DeviceIndex == DefaultDeviceIndex)
		{
			OutInfo = Devices[0];
		}
		else if (Devices.IsValidIndex(DeviceIndex))
		{
			OutInfo = Devices[DeviceIndex];
		}
		else
		{
			return false;
		}

		if (bIsStreamOpen.load(std::memory_order_acquire) &&
			(DeviceIndex == DefaultDeviceIndex || (ActiveDeviceId.IsEmpty() && DeviceIndex == 0) || OutInfo.DeviceId == ActiveDeviceId))
		{
			OutInfo.InputChannels = NumChannels;
			OutInfo.PreferredSampleRate = SampleRate;
		}

		return true;
	}

	bool FAudioCaptureWasmStream::OpenAudioCaptureStream(const FAudioCaptureDeviceParams& InParams, FOnAudioCaptureFunction InOnCapture, uint32 NumFramesDesired)
	{
		if (bIsStreamOpen.load(std::memory_order_acquire))
		{
			CloseStream();
		}

		if (InParams.PCMAudioEncoding != EPCMAudioEncoding::FLOATING_POINT_32 &&
			InParams.PCMAudioEncoding != EPCMAudioEncoding::PCM_16 &&
			InParams.PCMAudioEncoding != EPCMAudioEncoding::UNKNOWN)
		{
			UE_LOG(LogAudioCaptureCore, Warning, TEXT("AudioCaptureWasm: Unsupported PCM encoding (%d); only 32-bit float and 16-bit PCM are supported."), static_cast<int32>(InParams.PCMAudioEncoding));
			return false;
		}

		FString SelectedDeviceId;
		if (InParams.DeviceIndex != DefaultDeviceIndex)
		{
			TArray<FCaptureDeviceInfo> Devices;
			if (!WasmWebAudioCapture::GetInputDevices(Devices) || !Devices.IsValidIndex(InParams.DeviceIndex))
			{
				UE_LOG(LogAudioCaptureCore, Warning, TEXT("AudioCaptureWasm: Invalid DeviceIndex %d."), InParams.DeviceIndex);
				return false;
			}
			SelectedDeviceId = Devices[InParams.DeviceIndex].DeviceId;
		}

		WasmWebAudioCapture::FOpenParams OpenParams;
		OpenParams.DeviceId = SelectedDeviceId;
		OpenParams.RequestedSampleRate = (InParams.SampleRate != InvalidDeviceSampleRate && InParams.SampleRate > 0) ? InParams.SampleRate : 0;
		OpenParams.NumChannels = (InParams.NumInputChannels != InvalidDeviceChannelCount && InParams.NumInputChannels > 0)
			? FMath::Clamp(InParams.NumInputChannels, 1, 2)
			: 1;
		OpenParams.bEchoCancellation = InParams.bUseHardwareAEC;
		OpenParams.bNoiseSuppression = InParams.bUseHardwareAEC;
		OpenParams.bAutomaticGainControl = InParams.bUseHardwareAEC;

		int32 ActualSampleRate = 48000;
		int32 ActualChannels = 1;
		if (!WasmWebAudioCapture::OpenStream(OpenParams, ActualSampleRate, ActualChannels))
		{
			return false;
		}

		ActiveDeviceId = MoveTemp(SelectedDeviceId);
		SampleRate = ActualSampleRate;
		NumChannels = ActualChannels;
		FramesDesired = FMath::Clamp(NumFramesDesired > 0 ? NumFramesDesired : 1024u, 128u, 4096u);
		AudioEncoding = (InParams.PCMAudioEncoding == EPCMAudioEncoding::PCM_16)
			? EPCMAudioEncoding::PCM_16
			: EPCMAudioEncoding::FLOATING_POINT_32;
		OnCapture = MoveTemp(InOnCapture);
		TotalCapturedFrames.store(0, std::memory_order_release);
		bIsStreamOpen.store(true, std::memory_order_release);

		UE_LOG(LogAudioCaptureCore, Log, TEXT("AudioCaptureWasm: Opened capture stream (%d Hz, %d ch, %u frames/block)."), SampleRate, NumChannels, FramesDesired);
		return true;
	}

	bool FAudioCaptureWasmStream::CloseStream()
	{
		if (!bIsStreamOpen.load(std::memory_order_acquire))
		{
			return true;
		}

		StopStream();
		WasmWebAudioCapture::CloseStream();
		bIsStreamOpen.store(false, std::memory_order_release);
		OnCapture = nullptr;
		ActiveDeviceId.Empty();
		return true;
	}

	bool FAudioCaptureWasmStream::StartStream()
	{
		if (!bIsStreamOpen.load(std::memory_order_acquire))
		{
			return false;
		}
		if (bIsCapturing.load(std::memory_order_acquire))
		{
			return true;
		}

		bStopWorker.store(false, std::memory_order_release);
		bIsCapturing.store(true, std::memory_order_release);
		WasmWebAudioCapture::SetCapturing(true);

		if (!CaptureThread)
		{
			CaptureThread = FRunnableThread::Create(this, TEXT("AudioCaptureWasmWorker"), 128 * 1024, TPri_AboveNormal);
			if (!CaptureThread)
			{
				bIsCapturing.store(false, std::memory_order_release);
				WasmWebAudioCapture::SetCapturing(false);
				return false;
			}
		}

		return true;
	}

	bool FAudioCaptureWasmStream::StopStream()
	{
		if (!bIsStreamOpen.load(std::memory_order_acquire))
		{
			return false;
		}

		if (bIsCapturing.exchange(false, std::memory_order_acq_rel))
		{
			WasmWebAudioCapture::SetCapturing(false);
		}
		StopWorkerThread();
		return true;
	}

	bool FAudioCaptureWasmStream::AbortStream()
	{
		return CloseStream();
	}

	bool FAudioCaptureWasmStream::GetStreamTime(double& OutStreamTime)
	{
		if (!bIsStreamOpen.load(std::memory_order_acquire) || SampleRate <= 0)
		{
			return false;
		}
		OutStreamTime = static_cast<double>(TotalCapturedFrames.load(std::memory_order_acquire)) / static_cast<double>(SampleRate);
		return true;
	}

	void FAudioCaptureWasmStream::OnAudioCapture(void* InBuffer, uint32 InBufferFrames, double StreamTime, bool bOverflow)
	{
		if (OnCapture)
		{
			OnCapture(InBuffer, static_cast<int32>(InBufferFrames), NumChannels, SampleRate, StreamTime, bOverflow);
		}
	}

	bool FAudioCaptureWasmStream::GetInputDevicesAvailable(TArray<FCaptureDeviceInfo>& OutDevices)
	{
		return WasmWebAudioCapture::GetInputDevices(OutDevices);
	}

	bool FAudioCaptureWasmStream::GetIfHardwareFeatureIsSupported(EHardwareInputFeature FeatureType)
	{
		return WasmWebAudioCapture::IsHardwareFeatureSupported(FeatureType);
	}

	void FAudioCaptureWasmStream::SetHardwareFeatureEnabled(EHardwareInputFeature FeatureType, bool bEnabled)
	{
		WasmWebAudioCapture::SetHardwareFeatureEnabled(FeatureType, bEnabled);
	}

	void FAudioCaptureWasmStream::DrainRingBuffer(TArray<float>& FloatChunk, TArray<int16>& Int16Chunk)
	{
		FWasmCaptureBuffer& Ring = WasmWebAudioCapture::Buffer();
		const int32 DesiredSamples = static_cast<int32>(FramesDesired) * NumChannels;
		if (FloatChunk.Num() != DesiredSamples)
		{
			FloatChunk.SetNumUninitialized(DesiredSamples);
		}
		if (AudioEncoding == EPCMAudioEncoding::PCM_16 && Int16Chunk.Num() != DesiredSamples)
		{
			Int16Chunk.SetNumUninitialized(DesiredSamples);
		}

		while (!bStopWorker.load(std::memory_order_acquire) && Ring.Available() >= FramesDesired)
		{
			const uint32 PoppedFrames = Ring.PopInterleaved(FloatChunk.GetData(), FramesDesired, static_cast<uint32>(NumChannels));
			if (PoppedFrames == 0)
			{
				break;
			}

			const uint64 PrevFrames = TotalCapturedFrames.fetch_add(PoppedFrames, std::memory_order_acq_rel);
			const double StreamTime = SampleRate > 0 ? (static_cast<double>(PrevFrames) / static_cast<double>(SampleRate)) : 0.0;
			const bool bOverflow = Ring.TakeOverflow();

			if (AudioEncoding == EPCMAudioEncoding::PCM_16)
			{
				const int32 SampleCount = static_cast<int32>(PoppedFrames) * NumChannels;
				for (int32 I = 0; I < SampleCount; ++I)
				{
					const float Clamped = FMath::Clamp(FloatChunk[I], -1.0f, 1.0f);
					Int16Chunk[I] = static_cast<int16>(Clamped * 32767.0f);
				}
				OnAudioCapture(Int16Chunk.GetData(), PoppedFrames, StreamTime, bOverflow);
			}
			else
			{
				OnAudioCapture(FloatChunk.GetData(), PoppedFrames, StreamTime, bOverflow);
			}
		}
	}

	uint32 FAudioCaptureWasmStream::Run()
	{
		TArray<float> FloatChunk;
		TArray<int16> Int16Chunk;

		while (!bStopWorker.load(std::memory_order_acquire))
		{
			DrainRingBuffer(FloatChunk, Int16Chunk);

			if (CaptureEvent)
			{
				CaptureEvent->Wait(2);
			}
			else
			{
				FPlatformProcess::SleepNoStats(0.002f);
			}
		}

		return 0;
	}

	void FAudioCaptureWasmStream::Tick()
	{
		if (bStopWorker.load(std::memory_order_acquire) || !bIsCapturing.load(std::memory_order_acquire))
		{
			return;
		}
		DrainRingBuffer(SingleThreadFloatChunk, SingleThreadInt16Chunk);
	}

	void FAudioCaptureWasmStream::Stop()
	{
		bStopWorker.store(true, std::memory_order_release);
		if (CaptureEvent)
		{
			CaptureEvent->Trigger();
		}
	}

	void FAudioCaptureWasmStream::StopWorkerThread()
	{
		if (CaptureThread)
		{
			bStopWorker.store(true, std::memory_order_release);
			if (CaptureEvent)
			{
				CaptureEvent->Trigger();
			}
			CaptureThread->Kill(true);
			delete CaptureThread;
			CaptureThread = nullptr;
		}
	}
}
