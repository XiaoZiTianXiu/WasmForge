// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/FrameRate.h"

#define UE_API METAHUMANCAPTUREDATA_API

class UImgMediaSource;

namespace UE::MetaHuman
{

/** Brings together some sequencer and image sequence information for a specific track (A Sequenced "Image Track") */
class FSequencedImageTrackInfo
{
public:
	UE_API FSequencedImageTrackInfo(FFrameRate InSourceFrameRate, TRange<FFrameNumber> InSequenceFrameRange);
	UE_API ~FSequencedImageTrackInfo();

	UE_API FFrameRate GetSourceFrameRate() const;
	UE_API TRange<FFrameNumber> GetSequenceFrameRange() const;

private:
	FFrameRate SourceFrameRate;
	TRange<FFrameNumber> SequenceFrameRange;
};

METAHUMANCAPTUREDATA_API bool FrameRatesAreCompatible(FFrameRate InFirstFrameRate, FFrameRate InSecondFrameRate);
METAHUMANCAPTUREDATA_API bool TracksHaveCompatibleFrameRates(const TArray<FSequencedImageTrackInfo>& InSequencedImageTrackInfos);
METAHUMANCAPTUREDATA_API bool TracksHaveDifferentFrameRates(const TArray<FSequencedImageTrackInfo>& InSequencedImageTrackInfos);
METAHUMANCAPTUREDATA_API int32 FindFirstCommonFrameNumber(TArray<UE::MetaHuman::FSequencedImageTrackInfo> InSequencedImageTrackInfos);

METAHUMANCAPTUREDATA_API TArray<FFrameNumber> CalculateRateMatchingDropFrames(
	FFrameRate InTargetFrameRate,
	TArray<UE::MetaHuman::FSequencedImageTrackInfo> InSequencedImageTrackInfos
);

METAHUMANCAPTUREDATA_API TArray<FFrameNumber> CalculateRateMatchingDropFrames(
	FFrameRate InTargetFrameRate,
	TArray<UE::MetaHuman::FSequencedImageTrackInfo> InSequencedImageTrackInfos,
	const TRange<FFrameNumber>& InRangeLimit
);

}

#undef UE_API
