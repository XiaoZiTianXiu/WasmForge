// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "Containers/Array.h"
#include "Misc/Optional.h"
#include "Audio.h"

#define UE_API INTERCHANGEIMPORT_API

namespace UE::Interchange
{
	struct FSoundWaveFactoryInfo
	{
		int32 ChannelCount = 0;
		int32 SizeOfSample = 0;
		int32 NumSamples = 0;
		int32 NumFrames = 0;
		int32 SamplesPerSec = 0;
		int32 SampleDataOffset = -1;
	};

	struct FInterchangeAudioPayloadData
	{
		FSoundWaveFactoryInfo FactoryInfo;
		FWaveModInfo WaveModInfo;
		TArray<uint8> Buffer;
	};
}

struct FInterchangeAudioPayloadDataUtils
{
public:
	static UE_API TOptional<UE::Interchange::FInterchangeAudioPayloadData> GetAudioPayloadFromSourceFileKey(const FString& PayloadSourceFileKey);
};

#undef UE_API