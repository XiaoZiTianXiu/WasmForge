// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Transcoder/TmvMediaFrameProducer.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TmvMediaFrameProducer)

FTmvMediaFrameProducerTrackInfo UTmvMediaFrameProducer::GetVideoTrackInfo()	const
{
	FScopeLock lock(&TrackInfoLock);
	return 	VideoTrackInfo;
}

void UTmvMediaFrameProducer::SetVideoTrackInfo(const FTmvMediaFrameProducerTrackInfo& InVideoTrackInfo)
{
	FScopeLock lock(&TrackInfoLock);
	VideoTrackInfo = InVideoTrackInfo;
}

TOptional<FTimecode> UTmvMediaFrameProducer::GetStartTimecode() const
{
	FScopeLock lock(&TrackInfoLock);
	return StartTimecode;
}

TOptional<FFrameRate> UTmvMediaFrameProducer::GetStartTimecodeRate() const
{
	FScopeLock lock(&TrackInfoLock);
	return StartTimecodeRate;
}

void UTmvMediaFrameProducer::SetStartTimecode(const FTimecode& InStartTimecode)
{
	FScopeLock lock(&TrackInfoLock);
	StartTimecode.Emplace(InStartTimecode);
}

void UTmvMediaFrameProducer::SetStartTimecodeRate(const FFrameRate& InStartTimecodeRate)
{
	FScopeLock lock(&TrackInfoLock);
	StartTimecodeRate.Emplace(InStartTimecodeRate);
}
