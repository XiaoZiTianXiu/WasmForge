// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AudioMixer.h"
#include "Containers/Array.h"
#include "DSP/AlignedBuffer.h"
#include "IAudioExtensionPlugin.h"


namespace UE::ADM::Spatialization
{
	class ADMSPATIALIZATION_API FSourceDirectOut
	{
	public:
		FSourceDirectOut() = delete;
		FSourceDirectOut(const int32 InChannelIndex, const uint32 InNumSamples, Audio::IAudioMixerPlatformInterface* InMixerPlatform);
		~FSourceDirectOut();

		void ProcessDirectOut(const FAudioPluginSourceInputData& InInputData);
		void ProcessSilence();

		void SetIsActive(const bool bInIsActive) { bIsActive = bInIsActive;  }
		bool GetIsActive() const { return bIsActive; }

		void SetSourceId(const int32 InSourceId) { SourceId = InSourceId; }
		int32 GetSourceId() const { return SourceId; }

	private:
		static TUniquePtr<Audio::FAlignedFloatBuffer> SilienceBuffer;

		FCriticalSection DestructorCriticalSection;

		bool bIsActive = false;
		Audio::IAudioMixerPlatformInterface* MixerPlatform = nullptr;
		int32 SourceId = INDEX_NONE;
		int32 ChannelIndex = INDEX_NONE;

		void InitializeTempBuffers(const uint32 InNumSamples);
	};

} // namespace UE::ADM::Spatialization
