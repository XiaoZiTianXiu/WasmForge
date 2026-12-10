// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AudioCaptureCore.h"
#include "AudioCaptureDeviceInterface.h"

#if WITH_AUDIOCAPTURE_SDL
#include <atomic>

THIRD_PARTY_INCLUDES_START
#include <SDL3/SDL.h>
#include <SDL3/SDL_audio.h>
THIRD_PARTY_INCLUDES_END
#endif // WITH_AUDIOCAPTURE_SDL

namespace Audio
{
	class FAudioCaptureSDLStream : public IAudioCaptureStream
	{
	public:
		FAudioCaptureSDLStream();
		virtual ~FAudioCaptureSDLStream();

		//~ Begin IAudioCaptureStream
		virtual bool GetCaptureDeviceInfo(FCaptureDeviceInfo& OutInfo, int32 DeviceIndex) override;
		virtual bool OpenAudioCaptureStream(const FAudioCaptureDeviceParams& InParams, FOnAudioCaptureFunction InOnCapture, uint32 NumFramesDesired) override;
		virtual bool CloseStream() override;
		virtual bool StartStream() override;
		virtual bool StopStream() override;
		virtual bool AbortStream() override;
		virtual bool GetStreamTime(double& OutStreamTime) override;
		virtual int32 GetSampleRate() const override;
		virtual bool IsStreamOpen() const override;
		virtual bool IsCapturing() const override;
		virtual void OnAudioCapture(void* InBuffer, uint32 InBufferFrames, double StreamTime, bool bOverflow) override;
		virtual bool GetInputDevicesAvailable(TArray<FCaptureDeviceInfo>& OutDevices) override;
		//~ End IAudioCaptureStream

#if WITH_AUDIOCAPTURE_SDL
		// SDL audio-thread trampoline. Calls SDL_GetAudioStreamData and hands the buffer to OnAudioCapture.
		static void SDLCALL AudioCallbackTrampoline(void* UserData, SDL_AudioStream* Stream, int AdditionalAmount, int TotalAmount);
#endif // WITH_AUDIOCAPTURE_SDL

	private:
#if WITH_AUDIOCAPTURE_SDL
		SDL_AudioStream* AudioStream;
		FOnAudioCaptureFunction OnCapture;
		int32 NumChannels;
		int32 SampleRate;
		int32 BytesPerFrame;
		// Written on the SDL callback thread, read by GetStreamTime on the caller thread; relaxed is sufficient for a clock readout.
		std::atomic<uint64> FramesCaptured;
		// Fixed-capacity capture scratch, sized in OpenAudioCaptureStream so the realtime SDL callback
		// never allocates. SDL serializes callbacks and holds the device lock across teardown, so no UE lock needed.
		TArray<uint8> CaptureBuffer;
#endif // WITH_AUDIOCAPTURE_SDL
	};
} // namespace Audio
