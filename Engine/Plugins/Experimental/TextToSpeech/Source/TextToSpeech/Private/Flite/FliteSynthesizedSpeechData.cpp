// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if USING_FLITE
#include "Flite/FliteSynthesizedSpeechData.h"

FFliteSynthesizedSpeechData::FFliteSynthesizedSpeechData()
	: SampleRate(INDEX_NONE)
	, NumChannels(INDEX_NONE)
	, bIsLastChunk(false)
{
	
}

FFliteSynthesizedSpeechData::FFliteSynthesizedSpeechData(TArray<float> InSpeechBuffer, int32 InSampleRate, int32 InNumChannels)
	: SpeechBuffer(MoveTemp(InSpeechBuffer))
	, SampleRate(InSampleRate)
	, NumChannels(InNumChannels)
	, bIsLastChunk(false)
{
	
}

bool FFliteSynthesizedSpeechData::IsValid() const
{
	return NumChannels > 0
		&& NumChannels < 3
		&& SampleRate > 0;
}

void FFliteSynthesizedSpeechData::Reset()
{
	SpeechBuffer.Reset();
	SampleRate = INDEX_NONE;
	NumChannels = INDEX_NONE;
}

#endif