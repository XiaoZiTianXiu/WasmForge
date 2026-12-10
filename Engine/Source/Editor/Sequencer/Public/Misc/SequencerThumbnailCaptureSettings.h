// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ISequencer.h"
#include "Misc/FrameNumber.h"
#include "SequencerThumbnailCaptureSettings.generated.h"

class ISequencer;
class UMovieSceneSection;

/** Specifies which frame should be captured in a track. */
UENUM()
enum class ESequencerThumbnailCaptureTimeLocation : uint8
{
	/** Use the first frame */
	FirstFrame,
	/** Use the middle frame */
	MiddleFrame,
	/** Use the last frame */
	LastFrame,
	/** Use the frame at which the scrubber is currently positioned */
	CurrentFrame
};

/** Configures how a thumbnail is supposed to be captured for a level sequence */
USTRUCT()
struct FSequencerThumbnailCaptureSettings
{
	GENERATED_BODY()

	/** Specifies which frame should be captured in a track. */
	UPROPERTY(EditAnywhere, Category = General)
	ESequencerThumbnailCaptureTimeLocation CaptureFrameLocationRule = ESequencerThumbnailCaptureTimeLocation::CurrentFrame;
};

namespace UE::Sequencer
{
	/** @return The frame that Rule wants to get from Sequencer */
	SEQUENCER_API FFrameNumber GetFrameByRule(const ISequencer& Sequencer, ESequencerThumbnailCaptureTimeLocation Rule);
}