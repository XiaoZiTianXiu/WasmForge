// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Generators/AudioGenerator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AudioGenerator)

UAudioGenerator::UAudioGenerator() 
{
}

UAudioGenerator::~UAudioGenerator()
{
}

FAudioGeneratorHandle UAudioGenerator::AddGeneratorDelegate(FOnAudioGenerate InFunction)
{
	static int32 Id = 0;

	FAudioGeneratorHandle NewHandle;
	NewHandle.Id = Id++;

	FScopeLock Lock(&CritSect);
	OnGeneratedMap.Add(NewHandle.Id, MoveTemp(InFunction));
	return NewHandle;
}

void UAudioGenerator::RemoveGeneratorDelegate(FAudioGeneratorHandle InHandle)
{
	FScopeLock Lock(&CritSect);
	OnGeneratedMap.Remove(InHandle.Id);
}

void UAudioGenerator::Init(int32 InSampleRate, int32 InNumChannels)
{
	SampleRate = InSampleRate;
	NumChannels = InNumChannels;
}

void UAudioGenerator::OnGeneratedAudio(const float* InAudio, int32 NumSamples)
{
	FScopeLock Lock(&CritSect);
	for (auto& It : OnGeneratedMap)
	{
		It.Value(InAudio, NumSamples);
	}
}


