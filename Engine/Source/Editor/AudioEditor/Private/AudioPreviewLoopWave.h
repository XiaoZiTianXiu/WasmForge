// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Sound/SoundWaveProcedural.h"

#include "AudioPreviewLoopWave.generated.h"

/** Transient wave that plays a block of 16-bit PCM over and over, so a region can be previewed looping without editing its asset. */
UCLASS(Transient)
class UAudioPreviewLoopWave : public USoundWaveProcedural
{
	GENERATED_BODY()

public:
	/** Sets the interleaved samples to loop; call before playing. Samples must hold a whole number of frames. */
	void SetLoop(TArray<int16>&& InSamples, int32 InNumChannels, int32 InSampleRate);

	virtual void OnBeginGenerate() override;
	virtual int32 OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples) override;

private:
	TArray<int16> LoopSamples;

	// Read position in LoopSamples; only the audio render thread touches it once playing.
	int32 ReadIndex = 0;
};
