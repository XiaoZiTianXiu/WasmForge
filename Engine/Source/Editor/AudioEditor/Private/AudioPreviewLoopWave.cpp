// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioPreviewLoopWave.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AudioPreviewLoopWave)

void UAudioPreviewLoopWave::SetLoop(TArray<int16>&& InSamples, int32 InNumChannels, int32 InSampleRate)
{
	check(InNumChannels > 0 && InSamples.Num() > 0 && InSamples.Num() % InNumChannels == 0);

	LoopSamples = MoveTemp(InSamples);
	ReadIndex = 0;
	NumChannels = InNumChannels;
	SetSampleRate(InSampleRate);
	Duration = INDEFINITELY_LOOPING_DURATION;

	// The mixer drops samples past the last whole frame of each callback, which would shift the channels of a 5.1 loop,
	// so ask for whole frames. 512 frames also meets the base class's NumBufferUnderrunSamples minimum.
	NumSamplesToGeneratePerCallback = InNumChannels * 512;
}

void UAudioPreviewLoopWave::OnBeginGenerate()
{
	// A restarted voice, e.g. after virtualization, starts the region again.
	ReadIndex = 0;
}

int32 UAudioPreviewLoopWave::OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples)
{
	if (LoopSamples.IsEmpty())
	{
		return 0;
	}

	// Whole frames only, so ReadIndex stays on a frame boundary. The base class has drained OutAudio before asking.
	const int32 NumWholeSamples = NumSamples - NumSamples % NumChannels;
	OutAudio.SetNumUninitialized(NumWholeSamples * sizeof(int16));
	int16* Out = reinterpret_cast<int16*>(OutAudio.GetData());
	int32 Written = 0;
	while (Written < NumWholeSamples)
	{
		const int32 Count = FMath::Min(NumWholeSamples - Written, LoopSamples.Num() - ReadIndex);
		FMemory::Memcpy(Out + Written, LoopSamples.GetData() + ReadIndex, Count * sizeof(int16));
		Written += Count;
		ReadIndex = (ReadIndex + Count) % LoopSamples.Num();
	}
	return NumWholeSamples;
}
