// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IMediaSamples.h"
#include "SharedMemoryMediaSample.h"

/** This is the mostly empty media samples that only carries a single sample per frame,
 *  that the player provides.
 */
class FSharedMemoryMediaSamples : public IMediaSamples
{
public:

	FSharedMemoryMediaSamples()
	{

	}

	FSharedMemoryMediaSamples(const FSharedMemoryMediaSamples&) = delete;
	FSharedMemoryMediaSamples& operator=(const FSharedMemoryMediaSamples&) = delete;

public:

	//~ Begin IMediaSamples interface

	virtual bool FetchVideo(TRange<FTimespan> TimeRange, TSharedPtr<IMediaTextureSample, ESPMode::ThreadSafe>& OutSample) override
	{
		if (!CurrentSample.IsValid())
		{
			return false;
		}

		OutSample = CurrentSample;

		CurrentSample.Reset();

		return true;
	}

	virtual bool PeekVideoSampleTime(FMediaTimeStamp& TimeStamp) override
	{
		return false;
	}

	virtual void FlushSamples() override
	{
		CurrentSample.Reset();
	}

	//~ End IMediaSamples interface

public:

	TSharedPtr<FSharedMemoryMediaSample, ESPMode::ThreadSafe> CurrentSample;
};

