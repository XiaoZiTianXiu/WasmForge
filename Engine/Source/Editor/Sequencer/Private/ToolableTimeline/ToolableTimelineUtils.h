// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MVVM/Views/KeyRenderer.h"

class FCurveEditor;
class FReply;
class IKeyArea;
class IMovieSceneKeyExemptionsSection;
class ISequencer;
class SWidget;
class UMovieSceneSection;
struct FFrameRate;
struct FMovieSceneChannel;
struct FSequencerSelectedKey;

namespace UE::Sequencer::ToolableTimeline
{
	class FToolableTimeline;
	struct FChannelKeyCache;
}

namespace UE::Sequencer::ToolableTimeline::Utils
{

/** Convert a SequencerCore FKeyRenderer hittest query to FSequencerSelectedKeys */
TSet<FSequencerSelectedKey> KeyRendererResultToSelectedKeys(const TArrayView<const FKeyRenderer::FKeysForModel>& InKeys);

/** @return Time of the first key in a set of selected keys */
TOptional<FFrameTime> GetFirstKeyTime(const TSet<FSequencerSelectedKey>& InKeys);

/**
 * Determines the minimum and maximum key times from a given array of key times.
 * 
 * @param InKeyTimes The array of key times to process.
 * @param OutRange Reference to a variable that will be set to the range of key times.
 * 
 * @return True if the minimum and maximum times are different, false otherwise.
 */
bool GetMinMaxKeyRange(const TArray<FFrameNumber>& InKeyTimes, TRange<FFrameNumber>& OutRange);

/** Attempts to the the curve editor instance for a sequencer instance */
TSharedPtr<FCurveEditor> GetSequencerCurveEditor(const ISequencer& InSequencer);

/** Makes sure exclusive and inclusive frames are adjusted accordingly */
TRange<FFrameNumber> NormalizeRange(const TRange<FFrameNumber>& InRange);

/**
 * Adapts a range to the inclusive key query FMovieSceneChannelData::GetKeys() expects, which clamps
 * by bound value alone and would leak a key sitting exactly on an exclusive bound.
 *
 * @param InRange The frame range to adapt. Open bounds pass through unchanged.
 *
 * @return The range with exclusive bounds converted to their inclusive equivalents. Empty if the
 *         input is empty or spans no whole frame.
 */
TRange<FFrameNumber> MakeChannelKeyQueryRange(const TRange<FFrameNumber>& InRange);

/**
 * Resolves the pair every key exemption query needs, since neither half answers one on its own.
 *
 * @param InSection The section that may carry exempt keys.
 * @param InKeyArea The key area whose channel is queried.
 * @param OutExemptSection Set to the section's exemption trait, null when the pair could not be resolved.
 * @param OutChannel Set to the key area's channel, null when the pair could not be resolved.
 *
 * @return True when both were resolved, false otherwise.
 */
bool GetKeyExemptionContext(const UMovieSceneSection* InSection
	, const TSharedPtr<IKeyArea>& InKeyArea
	, const IMovieSceneKeyExemptionsSection*& OutExemptSection
	, const FMovieSceneChannel*& OutChannel);

/**
 * Snaps a translated key time to the display grid.
 *
 * An exempt key snaps by its drag delta rather than its absolute time. Absolute snapping rounds a switch
 * boundary's sub-frame companion onto its on-frame partner and collapses the boundary, while a snapped delta
 * holds the companion exactly its starting offset behind the partner. That only holds while the partner is on
 * the grid, since an off-grid partner rounds to a frame the companion's delta does not follow.
 *
 * @param InKeyCache The key being snapped, which carries its drag-start time and exemption flag.
 * @param InDeltaTickTime The tick time the key has been dragged by.
 * @param InTickResolution The tick resolution the times are in.
 * @param InDisplayRate The display grid to snap to.
 *
 * @return The snapped tick time.
 */
FFrameTime SnapTranslatedKeyTime(const FChannelKeyCache& InKeyCache
	, const FFrameTime& InDeltaTickTime
	, const FFrameRate& InTickResolution
	, const FFrameRate& InDisplayRate);

/**
 * Snaps a retimed key time to the display grid.
 *
 * Anchor retiming lerps rather than translates, so there is no shared delta to snap. An exempt key instead
 * snaps its absolute time and re-adds its starting sub-frame offset, which keeps the companion off its partner
 * but can leave the pair a frame apart where the two round differently. Prefer SnapTranslatedKeyTime wherever
 * a shared delta exists.
 *
 * @param InKeyCache The key being snapped, which carries its drag-start time and exemption flag.
 * @param InNewFrameTime The retimed tick time to snap.
 * @param InTickResolution The tick resolution the times are in.
 * @param InDisplayRate The display grid to snap to.
 *
 * @return The snapped tick time.
 */
FFrameTime SnapRetimedKeyTime(const FChannelKeyCache& InKeyCache
	, const FFrameTime& InNewFrameTime
	, const FFrameRate& InTickResolution
	, const FFrameRate& InDisplayRate);

/**
 * Converts a sequencer tick frame number to its string representation based on the provided formatting options.
 * 
 * @param InSequencer The sequencer instance providing context for numeric type interface and settings.
 * @param InFrame The frame number to be converted to a string.
 * @param bInRemoveLeadingZeros If true, leading zeros will be removed from the resulting string.
 * @param bInUnsigned If true, the resulting string will be treated as an unsigned value (no negative sign).
 * 
 * @return A string representation of the frame number, formatted according to the specified options.
 *         Returns an empty string if the numeric type interface is invalid.
 */
FString TickFrameToString(const ISequencer& InSequencer
	, const FFrameNumber& InFrame, const bool bInRemoveLeadingZeros, const bool bInUnsigned);

/**
 * Cleans and modifies a tick frame string by removing unwanted characters and optionally removing leading zeros.
 * 
 * @param InSequencer A reference to the sequencer instance that provides settings for formatting the string.
 * @param InString The input string representing a tick frame.
 * @param bInRemoveLeadingZeros A boolean indicating whether to remove leading zeros from the string.
 * @param bInUnsigned A boolean specifying whether the number should be treated as unsigned.
 * 
 * @return The cleaned and formatted tick frame string.
 */
FString CleanTickFrameString(const ISequencer& InSequencer
	, const FString& InString, const bool bInRemoveLeadingZeros, const bool bInUnsigned);

/**
 * Removes leading zeros from a string representation of a frame, based on the sequencer's time display format settings.
 * 
 * @param InSequencer Reference to the sequencer containing settings and numeric type interfaces.
 * @param InOutString The string to be processed. Leading zeros are removed and the string is updated in place.
 * 
 * @return True if the string was modified, false otherwise.
 */
bool RemoveFrameStringLeadingZeros(const ISequencer& InSequencer, FString& InOutString);

/**
 * Generates a tick range that corresponds to a specific display frame.
 * 
 * @param InDisplayFrame The frame number in the display rate to generate the tick range for.
 * @param InDisplayRate The display frame rate used to interpret the display frame.
 * @param InTickResolution The tick resolution frame rate to which the display frame is transformed.
 * 
 * @return The tick range in terms of frame numbers at the specified tick resolution, from the first
 *         tick of the target frame to the last tick before the next frame, both inclusive.
 */
TRange<FFrameNumber> MakeTickRangeFromDisplayFrame(const FFrameNumber InDisplayFrame
	, const FFrameRate& InDisplayRate, const FFrameRate& InTickResolution);

/**
 * @return True if the Control modifier must be held to move keys, based on the toolable timeline settings.
 *         Defaults to true when the settings are unavailable.
 */
bool ShouldUseControlModifierToMoveKeys();

/**
 * @return The standard handled reply for starting a mouse drag interaction.
 *         Prevents throttling, and captures the mouse with high precision movement
 *         unless the widget already holds the capture.
 */
FReply MakeDragCaptureReply(const TSharedRef<SWidget>& InOwnerWidget);

/** True while the timeline widget or its time slider holds the mouse capture that drives a drag */
bool HasTimelineMouseCapture(const FToolableTimeline& InTimeline);

/** @return True when the section carries exempt keys and the channel is its switch channel */
bool IsSwitchChannel(const UMovieSceneSection* const InSection, const FMovieSceneChannel* const InChannel);

} // namespace UE::Sequencer::ToolableTimeline::Utils
