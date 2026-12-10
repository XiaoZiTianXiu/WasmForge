// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioMixer.h"
#include "DSP/FileEncoder.h"

#include <atomic>

// Any platform defines
namespace Audio
{
	class FMixerPlatformNonRealtime : public IAudioMixerPlatformInterface
	{

	public:

		FMixerPlatformNonRealtime(float InSampleRate = 48000, float InNumChannels = 2);
		~FMixerPlatformNonRealtime();

		NONREALTIMEAUDIORENDERER_API void RenderAudio(double NumSecondsToRender);

		/**
		 * Sets whether only the device's owner renders it. When true, the device's Update (including the one the
		 * engine runs on every device each tick) renders nothing, so the device advances only through RenderAudio.
		 * Update still does everything else. Ignored while au.nrt.AllowRenderOnRequestOnly is 0.
		 */
		void SetRenderOnRequestOnly(bool bInRenderOnRequestOnly)
		{
			bRenderOnRequestOnly.store(bInRenderOnRequestOnly, std::memory_order_relaxed);
		}

		bool IsRenderOnRequestOnly() const
		{
			return bRenderOnRequestOnly.load(std::memory_order_relaxed);
		}

		void OpenFileToWriteAudioTo(const FString& OutPath);
		void CloseFile();

		//~ Begin IAudioMixerPlatformInterface
		virtual FString GetPlatformApi() const override { return TEXT("NonRealtime"); }
		virtual bool InitializeHardware() override;
		virtual bool CheckAudioDeviceChange() override;
		virtual bool TeardownHardware() override;
		virtual bool IsInitialized() const override;
		virtual bool GetNumOutputDevices(uint32& OutNumOutputDevices) override;
		virtual bool GetOutputDeviceInfo(const uint32 InDeviceIndex, FAudioPlatformDeviceInfo& OutInfo) override;
		virtual bool GetDefaultOutputDeviceIndex(uint32& OutDefaultDeviceIndex) const override;
		virtual bool OpenAudioStream(const FAudioMixerOpenStreamParams& Params) override;
		virtual bool CloseAudioStream() override;
		virtual bool StartAudioStream() override;
		virtual bool StopAudioStream() override;
		UE_DEPRECATED_OVERRIDE(5.6, "Please use new version MoveAudioStreamToNewAudioDevice which takes no parameters.")
		virtual bool MoveAudioStreamToNewAudioDevice(const FString& InNewDeviceId) override;
		virtual void ResumePlaybackOnNewDevice() override;
		virtual FAudioPlatformDeviceInfo GetPlatformDeviceInfo() const override;
		virtual void SubmitBuffer(const uint8* Buffer) override;
		virtual FString GetDefaultDeviceName() override;
		virtual FAudioPlatformSettings GetPlatformSettings() const override;
		virtual void OnHardwareUpdate() override;
		virtual bool IsNonRealtime() const override;
		virtual void FadeOut() override;

		virtual void FadeIn() override;

		//~ End IAudioMixerPlatformInterface

	private:
		float SampleRate;
		int32 NumChannels;

		// How much audio time has actually been rendered? Incremented by RenderAudio at fixed precision.
		double TotalDurationRendered;
		// How much time does the user want to have rendered? This prevents drift over time where we render more audio on a given frame than asked.
		double TotalDesiredRender;

		// This is retrieved from the tick interval on InitializeHardware.
		double TickDelta;

		uint32 bIsInitialized : 1;
		uint32 bIsDeviceOpen : 1;

		// Set by the owner on the game thread, read by Update on the audio thread.
		std::atomic<bool> bRenderOnRequestOnly = false;

		TUniquePtr<FAudioFileWriter> AudioFileWriter;

	protected:
		virtual uint32 RunInternal() override;

	};

}

