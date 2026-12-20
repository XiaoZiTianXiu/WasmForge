// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioCaptureCore.h"
#include "HAL/Event.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Misc/SingleThreadRunnable.h"

#include <atomic>

namespace Audio
{
	class FAudioCaptureWasmStream final : public IAudioCaptureStream, public FRunnable, public FSingleThreadRunnable
	{
	public:
		FAudioCaptureWasmStream();
		virtual ~FAudioCaptureWasmStream() override;

		// Begin IAudioCaptureStream overrides
		virtual bool GetCaptureDeviceInfo(FCaptureDeviceInfo& OutInfo, int32 DeviceIndex) override;
		virtual bool OpenAudioCaptureStream(const FAudioCaptureDeviceParams& InParams, FOnAudioCaptureFunction InOnCapture, uint32 NumFramesDesired) override;
		virtual bool CloseStream() override;
		virtual bool StartStream() override;
		virtual bool StopStream() override;
		virtual bool AbortStream() override;
		virtual bool GetStreamTime(double& OutStreamTime) override;
		virtual int32 GetSampleRate() const override { return SampleRate; }
		virtual bool IsStreamOpen() const override { return bIsStreamOpen.load(std::memory_order_acquire); }
		virtual bool IsCapturing() const override { return bIsCapturing.load(std::memory_order_acquire); }
		virtual void OnAudioCapture(void* InBuffer, uint32 InBufferFrames, double StreamTime, bool bOverflow) override;
		virtual bool GetInputDevicesAvailable(TArray<FCaptureDeviceInfo>& OutDevices) override;
		virtual bool GetIfHardwareFeatureIsSupported(EHardwareInputFeature FeatureType) override;
		virtual void SetHardwareFeatureEnabled(EHardwareInputFeature FeatureType, bool bEnabled) override;
		// End IAudioCaptureStream overrides

		// Begin FRunnable overrides
		virtual uint32 Run() override;
		virtual void Stop() override;
		virtual FSingleThreadRunnable* GetSingleThreadInterface() override { return this; }
		// End FRunnable overrides

		// Begin FSingleThreadRunnable overrides
		virtual void Tick() override;
		// End FSingleThreadRunnable overrides

	private:
		void DrainRingBuffer(TArray<float>& FloatChunk, TArray<int16>& Int16Chunk);
		void StopWorkerThread();

		FOnAudioCaptureFunction OnCapture;
		int32 SampleRate = 48000;
		int32 NumChannels = 1;
		uint32 FramesDesired = 1024;
		EPCMAudioEncoding AudioEncoding = DefaultDeviceEncoding;
		FString ActiveDeviceId;

		std::atomic<bool> bIsStreamOpen{false};
		std::atomic<bool> bIsCapturing{false};
		std::atomic<bool> bStopWorker{false};
		std::atomic<uint64> TotalCapturedFrames{0};

		TArray<float> SingleThreadFloatChunk;
		TArray<int16> SingleThreadInt16Chunk;

		FRunnableThread* CaptureThread = nullptr;
		FEvent* CaptureEvent = nullptr;
	};
}
