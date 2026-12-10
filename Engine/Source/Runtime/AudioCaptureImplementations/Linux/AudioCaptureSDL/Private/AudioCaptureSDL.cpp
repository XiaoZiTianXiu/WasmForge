// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioCaptureSDL.h"
#include "AudioCaptureCoreLog.h"

#if WITH_AUDIOCAPTURE_SDL

namespace Audio
{
	namespace
	{
		// Multiple of the requested callback size to reserve for the capture buffer, absorbing normal
		// callback-size jitter so the realtime callback never reallocates.
		constexpr int32 CaptureBufferCallbackHeadroom = 4;

		bool ToSDLAudioFormat(EPCMAudioEncoding InEncoding, SDL_AudioFormat& OutFormat, int32& OutBytesPerSample)
		{
			switch (InEncoding)
			{
			case EPCMAudioEncoding::PCM_8:
				OutFormat = SDL_AUDIO_S8;
				OutBytesPerSample = 1;
				return true;
			case EPCMAudioEncoding::PCM_16:
				OutFormat = SDL_AUDIO_S16LE;
				OutBytesPerSample = 2;
				return true;
			case EPCMAudioEncoding::PCM_32:
				OutFormat = SDL_AUDIO_S32LE;
				OutBytesPerSample = 4;
				return true;
			case EPCMAudioEncoding::UNKNOWN:
			case EPCMAudioEncoding::FLOATING_POINT_32:
				OutFormat = SDL_AUDIO_F32LE;
				OutBytesPerSample = 4;
				return true;
			// SDL3 has no native 24-bit or 64-bit float audio formats.
			case EPCMAudioEncoding::PCM_24:
			case EPCMAudioEncoding::PCM_24_IN_32:
			case EPCMAudioEncoding::FLOATING_POINT_64:
			default:
				return false;
			}
		}

		void FillDeviceInfoFromSDL(SDL_AudioDeviceID PhysicalId, FCaptureDeviceInfo& OutInfo)
		{
			const char* DeviceName = SDL_GetAudioDeviceName(PhysicalId);
			SDL_AudioSpec Spec;
			FMemory::Memzero(Spec);
			int32 SampleFrames = 0;
			const bool bGotFormat = SDL_GetAudioDeviceFormat(PhysicalId, &Spec, &SampleFrames);

			if (DeviceName != nullptr)
			{
				OutInfo.DeviceName = FString(UTF8_TO_TCHAR(DeviceName));
			}
			else
			{
				OutInfo.DeviceName = FString::Printf(TEXT("Audio Device %u"), PhysicalId);
			}
			OutInfo.DeviceId = FString::Printf(TEXT("%u"), PhysicalId);
			OutInfo.InputChannels = bGotFormat ? Spec.channels : 1;
			OutInfo.PreferredSampleRate = bGotFormat ? Spec.freq : 48000;
			OutInfo.bSupportsHardwareAEC = false;
		}
	}

	FAudioCaptureSDLStream::FAudioCaptureSDLStream()
		: AudioStream(nullptr)
		, NumChannels(0)
		, SampleRate(0)
		, BytesPerFrame(0)
		, FramesCaptured(0)
	{
	}

	FAudioCaptureSDLStream::~FAudioCaptureSDLStream()
	{
		CloseStream();
	}

	void SDLCALL FAudioCaptureSDLStream::AudioCallbackTrampoline(void* UserData, SDL_AudioStream* Stream, int AdditionalAmount, int /*TotalAmount*/)
	{
		if (AdditionalAmount <= 0 || UserData == nullptr || Stream == nullptr)
		{
			return;
		}

		FAudioCaptureSDLStream* Self = static_cast<FAudioCaptureSDLStream*>(UserData);
		if (Self->BytesPerFrame <= 0)
		{
			return;
		}

		// SDL queues recorded data rather than dropping it, so prefer to drain the whole backlog and keep
		// latency low, but never read past the buffer reserved at open time (no realtime reallocation).
		// A backlog larger than we can drain this call means the consumer fell behind: this stream's
		// input-overrun condition, reported via bOverflow. When SDL_GetAudioStreamAvailable reports nothing
		// queued (-1 on error or 0 when the stream is empty), fall back to just the immediate request.
		const int RawAvailable = SDL_GetAudioStreamAvailable(Stream);
		const int Available = (RawAvailable > 0) ? RawAvailable : AdditionalAmount;
		const int Capacity = Self->CaptureBuffer.Num() - (Self->CaptureBuffer.Num() % Self->BytesPerFrame);
		const int BytesToRead = FMath::Min(FMath::Max(AdditionalAmount, Available), Capacity);
		const bool bOverflow = Available > BytesToRead;

		const int BytesRead = SDL_GetAudioStreamData(Stream, Self->CaptureBuffer.GetData(), BytesToRead);
		if (BytesRead > 0)
		{
			const uint32 NumFrames = (uint32)(BytesRead / Self->BytesPerFrame);
			Self->OnAudioCapture(Self->CaptureBuffer.GetData(), NumFrames, 0.0, bOverflow);
		}
	}

	bool FAudioCaptureSDLStream::GetCaptureDeviceInfo(FCaptureDeviceInfo& OutInfo, int32 DeviceIndex)
	{
		int32 Count = 0;
		SDL_AudioDeviceID* Devices = SDL_GetAudioRecordingDevices(&Count);

		SDL_AudioDeviceID PhysicalId = 0;
		if (DeviceIndex == DefaultDeviceIndex)
		{
			// Resolve the default-recording sentinel to the concrete physical device ID by
			// name match. Returning the sentinel value here makes the DeviceId string
			// ("4294967294") disagree with what GetInputDevicesAvailable reports for the
			// same hardware ("22" or similar), and downstream callers (e.g. Take Recorder's
			// GetDeviceChannelCount) match devices by DeviceId string equality.
			const char* DefaultName = SDL_GetAudioDeviceName(SDL_AUDIO_DEVICE_DEFAULT_RECORDING);
			if (Devices != nullptr && DefaultName != nullptr)
			{
				for (int32 Index = 0; Index < Count; ++Index)
				{
					const char* DeviceName = SDL_GetAudioDeviceName(Devices[Index]);
					if (DeviceName != nullptr && SDL_strcmp(DeviceName, DefaultName) == 0)
					{
						PhysicalId = Devices[Index];
						break;
					}
				}
			}
			if (PhysicalId == 0)
			{
				// Fall back to the sentinel if name lookup failed; the returned info will
				// still describe the right device but the ID will not round-trip.
				PhysicalId = SDL_AUDIO_DEVICE_DEFAULT_RECORDING;
			}
		}
		else if (Devices != nullptr && DeviceIndex >= 0 && DeviceIndex < Count)
		{
			PhysicalId = Devices[DeviceIndex];
		}
		else
		{
			if (Devices != nullptr)
			{
				SDL_free(Devices);
			}
			return false;
		}

		FillDeviceInfoFromSDL(PhysicalId, OutInfo);

		if (Devices != nullptr)
		{
			SDL_free(Devices);
		}
		return true;
	}

	bool FAudioCaptureSDLStream::OpenAudioCaptureStream(const FAudioCaptureDeviceParams& InParams, FOnAudioCaptureFunction InOnCapture, uint32 NumFramesDesired)
	{
		if (AudioStream != nullptr)
		{
			CloseStream();
		}

		SDL_AudioFormat Format;
		int32 BytesPerSample = 0;
		if (!ToSDLAudioFormat(InParams.PCMAudioEncoding, Format, BytesPerSample))
		{
			UE_LOGF(LogAudioCaptureCore, Error, "AudioCaptureSDL: unsupported PCM audio encoding %d", (int32)InParams.PCMAudioEncoding);
			return false;
		}

		SDL_AudioDeviceID PhysicalId = SDL_AUDIO_DEVICE_DEFAULT_RECORDING;
		if (InParams.DeviceIndex != DefaultDeviceIndex)
		{
			int32 Count = 0;
			SDL_AudioDeviceID* Devices = SDL_GetAudioRecordingDevices(&Count);
			if (Devices == nullptr || InParams.DeviceIndex < 0 || InParams.DeviceIndex >= Count)
			{
				if (Devices != nullptr)
				{
					SDL_free(Devices);
				}
				UE_LOGF(LogAudioCaptureCore, Error, "AudioCaptureSDL: device index %d out of range", InParams.DeviceIndex);
				return false;
			}
			PhysicalId = Devices[InParams.DeviceIndex];
			SDL_free(Devices);
		}

		// Default channel count / sample rate to whatever the device reports when caller passes the sentinels.
		SDL_AudioSpec DeviceSpec;
		FMemory::Memzero(DeviceSpec);
		int32 DeviceSampleFrames = 0;
		SDL_GetAudioDeviceFormat(PhysicalId, &DeviceSpec, &DeviceSampleFrames);

		const int32 RequestedChannels = (InParams.NumInputChannels == InvalidDeviceChannelCount)
			? FMath::Clamp((int32)DeviceSpec.channels, 1, 8)
			: InParams.NumInputChannels;

		const int32 RequestedSampleRate = (InParams.SampleRate == InvalidDeviceSampleRate)
			? ((DeviceSpec.freq > 0) ? DeviceSpec.freq : 48000)
			: InParams.SampleRate;

		const SDL_AudioSpec DesiredSpec = { Format, RequestedChannels, RequestedSampleRate };

		OnCapture = MoveTemp(InOnCapture);
		NumChannels = RequestedChannels;
		SampleRate = RequestedSampleRate;
		BytesPerFrame = BytesPerSample * NumChannels;
		FramesCaptured.store(0, std::memory_order_relaxed);

		// Pre-size the capture scratch to several callbacks' worth so the realtime callback never reallocates.
		// Reads are bounded to this capacity; any backlog beyond it is reported as an overrun.
		const int32 RequestedFrames = (NumFramesDesired > 0) ? (int32)NumFramesDesired : 1024;
		CaptureBuffer.SetNumUninitialized(RequestedFrames * BytesPerFrame * CaptureBufferCallbackHeadroom, EAllowShrinking::No);

		AudioStream = SDL_OpenAudioDeviceStream(PhysicalId, &DesiredSpec, &AudioCallbackTrampoline, this);
		if (AudioStream == nullptr)
		{
			UE_LOGF(LogAudioCaptureCore, Error, "AudioCaptureSDL: SDL_OpenAudioDeviceStream failed: %s", SDL_GetError());
			OnCapture = FOnAudioCaptureFunction();
			NumChannels = 0;
			SampleRate = 0;
			BytesPerFrame = 0;
			return false;
		}

		// SDL3 recording streams open paused; StartStream() resumes capture.
		return true;
	}

	bool FAudioCaptureSDLStream::CloseStream()
	{
		if (AudioStream == nullptr)
		{
			return false;
		}

		SDL_DestroyAudioStream(AudioStream);
		AudioStream = nullptr;
		FramesCaptured.store(0, std::memory_order_relaxed);
		OnCapture = FOnAudioCaptureFunction();
		return true;
	}

	bool FAudioCaptureSDLStream::StartStream()
	{
		if (AudioStream == nullptr)
		{
			return false;
		}

		if (!SDL_ResumeAudioStreamDevice(AudioStream))
		{
			UE_LOGF(LogAudioCaptureCore, Error, "AudioCaptureSDL: SDL_ResumeAudioStreamDevice failed: %s", SDL_GetError());
			return false;
		}
		return true;
	}

	bool FAudioCaptureSDLStream::StopStream()
	{
		if (AudioStream == nullptr)
		{
			return false;
		}

		if (!SDL_PauseAudioStreamDevice(AudioStream))
		{
			UE_LOGF(LogAudioCaptureCore, Error, "AudioCaptureSDL: SDL_PauseAudioStreamDevice failed: %s", SDL_GetError());
			return false;
		}
		return true;
	}

	bool FAudioCaptureSDLStream::AbortStream()
	{
		if (AudioStream == nullptr)
		{
			return false;
		}

		SDL_PauseAudioStreamDevice(AudioStream);
		SDL_ClearAudioStream(AudioStream);
		return CloseStream();
	}

	bool FAudioCaptureSDLStream::GetStreamTime(double& OutStreamTime)
	{
		if (AudioStream == nullptr || SampleRate <= 0)
		{
			OutStreamTime = 0.0;
			return false;
		}
		OutStreamTime = (double)FramesCaptured.load(std::memory_order_relaxed) / (double)SampleRate;
		return true;
	}

	int32 FAudioCaptureSDLStream::GetSampleRate() const
	{
		return SampleRate;
	}

	bool FAudioCaptureSDLStream::IsStreamOpen() const
	{
		return AudioStream != nullptr;
	}

	bool FAudioCaptureSDLStream::IsCapturing() const
	{
		if (AudioStream == nullptr)
		{
			return false;
		}
		return !SDL_AudioStreamDevicePaused(AudioStream);
	}

	void FAudioCaptureSDLStream::OnAudioCapture(void* InBuffer, uint32 InBufferFrames, double /*StreamTime*/, bool bOverflow)
	{
		const uint64 TotalFrames = FramesCaptured.fetch_add(InBufferFrames, std::memory_order_relaxed) + InBufferFrames;
		if (OnCapture)
		{
			const double StreamTimeSeconds = (SampleRate > 0) ? ((double)TotalFrames / (double)SampleRate) : 0.0;
			OnCapture(InBuffer, (int32)InBufferFrames, NumChannels, SampleRate, StreamTimeSeconds, bOverflow);
		}
	}

	bool FAudioCaptureSDLStream::GetInputDevicesAvailable(TArray<FCaptureDeviceInfo>& OutDevices)
	{
		OutDevices.Reset();

		const char* CurrentDriver = SDL_GetCurrentAudioDriver();
		const bool bAudioInited = SDL_WasInit(SDL_INIT_AUDIO) != 0;
		UE_LOGF(LogAudioCaptureCore, Verbose, "AudioCaptureSDL: enumerating recording devices (driver=%s, audio_inited=%d)",
			(CurrentDriver != nullptr) ? CurrentDriver : "<null>", bAudioInited ? 1 : 0);

		int Count = 0;
		SDL_AudioDeviceID* Devices = SDL_GetAudioRecordingDevices(&Count);
		if (Devices == nullptr)
		{
			UE_LOGF(LogAudioCaptureCore, Warning, "AudioCaptureSDL: SDL_GetAudioRecordingDevices returned null (count=%d): %s",
				Count, SDL_GetError());
			return false;
		}

		UE_LOGF(LogAudioCaptureCore, Verbose, "AudioCaptureSDL: SDL_GetAudioRecordingDevices returned %d device(s)", Count);

		OutDevices.Reserve(Count);
		for (int Index = 0; Index < Count; ++Index)
		{
			FCaptureDeviceInfo Info;
			FillDeviceInfoFromSDL(Devices[Index], Info);
			UE_LOGF(LogAudioCaptureCore, Verbose, "AudioCaptureSDL: device[%d] id=%u name=\"%ls\" channels=%d rate=%d",
				Index, (uint32)Devices[Index], *Info.DeviceName, Info.InputChannels, Info.PreferredSampleRate);
			OutDevices.Add(MoveTemp(Info));
		}

		SDL_free(Devices);
		return true;
	}

} // namespace Audio

#else // !WITH_AUDIOCAPTURE_SDL

namespace Audio
{
	FAudioCaptureSDLStream::FAudioCaptureSDLStream()
	{
	}

	FAudioCaptureSDLStream::~FAudioCaptureSDLStream()
	{
	}

	bool FAudioCaptureSDLStream::GetCaptureDeviceInfo(FCaptureDeviceInfo& /*OutInfo*/, int32 /*DeviceIndex*/)
	{
		return false;
	}

	bool FAudioCaptureSDLStream::OpenAudioCaptureStream(const FAudioCaptureDeviceParams& /*InParams*/, FOnAudioCaptureFunction /*InOnCapture*/, uint32 /*NumFramesDesired*/)
	{
		return false;
	}

	bool FAudioCaptureSDLStream::CloseStream()
	{
		return false;
	}

	bool FAudioCaptureSDLStream::StartStream()
	{
		return false;
	}

	bool FAudioCaptureSDLStream::StopStream()
	{
		return false;
	}

	bool FAudioCaptureSDLStream::AbortStream()
	{
		return false;
	}

	bool FAudioCaptureSDLStream::GetStreamTime(double& OutStreamTime)
	{
		OutStreamTime = 0.0;
		return false;
	}

	int32 FAudioCaptureSDLStream::GetSampleRate() const
	{
		return 0;
	}

	bool FAudioCaptureSDLStream::IsStreamOpen() const
	{
		return false;
	}

	bool FAudioCaptureSDLStream::IsCapturing() const
	{
		return false;
	}

	void FAudioCaptureSDLStream::OnAudioCapture(void* /*InBuffer*/, uint32 /*InBufferFrames*/, double /*StreamTime*/, bool /*bOverflow*/)
	{
	}

	bool FAudioCaptureSDLStream::GetInputDevicesAvailable(TArray<FCaptureDeviceInfo>& /*OutDevices*/)
	{
		return false;
	}
} // namespace Audio

#endif // WITH_AUDIOCAPTURE_SDL
