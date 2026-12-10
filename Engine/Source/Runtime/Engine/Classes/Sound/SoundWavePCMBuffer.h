// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "HAL/CriticalSection.h"
#include "Sound/SoundWave.h"
#include "Templates/SharedPointer.h"

#include "SoundWavePCMBuffer.generated.h"

/**
 * A Sound Wave that plays 16-bit PCM held in memory, such as a recording made at runtime. It needs no editor or cooked
 * audio data, so it plays in every build. Every playback reads the same samples from the start (or its start time), so the
 * wave can be replayed and overlapped. It loops when bLooping is set on the wave; looping set elsewhere, such as by a Sound
 * Cue, restarts it rather than looping seamlessly. MetaSound Wave Players and other readers of a wave's proxy can't read
 * it; GetPCMData returns the samples. Never saved.
 */
UCLASS(MinimalAPI, Transient)
class USoundWavePCMBuffer : public USoundWave
{
	GENERATED_BODY()

public:
	ENGINE_API USoundWavePCMBuffer(const FObjectInitializer& ObjectInitializer);

	/**
	 * Replaces the audio the wave plays, interleaved by channel. A trailing partial frame is dropped. Sounds already playing
	 * keep the audio they started with.
	 */
	ENGINE_API void SetPCMData(TArray<int16> InSamples, int32 InNumChannels, int32 InSampleRate);

	/** The interleaved samples the wave plays. */
	ENGINE_API TArray<int16> GetPCMData() const;

	//~ Begin USoundBase Interface
	ENGINE_API virtual ISoundGeneratorPtr CreateSoundGenerator(const FSoundGeneratorInitParams& InParams) override;
	//~ End USoundBase Interface

	//~ Begin UObject Interface
	ENGINE_API virtual void GetResourceSizeEx(FResourceSizeEx& CumulativeResourceSize) override;
	//~ End UObject Interface

	struct FPCMData
	{
		TArray<int16> Samples;
		int32 NumChannels = 1;
		int32 SampleRate = 48000;
	};

private:
	// Generators are created on the audio thread while SetPCMData may run on the game thread.
	mutable FCriticalSection PCMDataSection;
	TSharedPtr<const FPCMData, ESPMode::ThreadSafe> PCMData;
};
