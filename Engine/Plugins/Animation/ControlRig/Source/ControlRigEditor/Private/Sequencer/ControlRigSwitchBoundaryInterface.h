// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Sequencer/SequencerSwitchBoundaryTracker.h"

/**
 * Switch-boundary adapter for Control Rig space-switch channels. Lives in ControlRigEditor (not the generic
 * MovieSceneTools tracker) because it knows the space channel types; reactions delegate to FControlRigSpaceChannelHelpers.
 */
class FSpaceSwitchBoundaryInterface : public ISwitchBoundaryInterface
{
public:
	virtual void GetSwitchChannels(UMovieSceneSection* InSection, TArray<FSwitchBoundaryChannel>& OutChannels) override;
	virtual void GetBoundaryFrames(const FSwitchBoundaryChannel& InBoundary, TArray<FFrameNumber>& OutFrames) override;
	virtual void GetSwitchKeys(const FSwitchBoundaryChannel& InBoundary, TArray<TPair<FKeyHandle, FFrameNumber>>& OutKeys) override;
	virtual void GetCompanionChannels(const FSwitchBoundaryChannel& InBoundary,
		TArray<FMovieSceneFloatChannel*>& OutFloatChannels, TArray<FMovieSceneDoubleChannel*>& OutDoubleChannels) override;
	virtual FString DescribeBoundary(const FSwitchBoundaryChannel& InBoundary) const override;

	virtual void OnSwitchKeyDeleted(const FSwitchBoundaryChannel& InBoundary,
		TArrayView<const FKeyAddOrDeleteEventItem> InDeletedItems, const TSharedPtr<ISequencer>& InSequencer) override;

	virtual void CompensateAtBoundary(const FSwitchBoundaryChannel& InBoundary, FFrameNumber InBoundaryTime,
		bool bCompPreviousTick, const TSharedPtr<ISequencer>& InSequencer) override;
	virtual void RecompensateTraversedFrames(const FSwitchBoundaryChannel& InBoundary,
		FFrameNumber InOldFrame, FFrameNumber InNewFrame, bool bOldFrameAuthored, FFrameNumber InDragStartFrame,
		const FSwitchBoundaryPairValues& InCarriedPair, const TSharedPtr<ISequencer>& InSequencer) override;

	virtual void OnSwitchDragEnded() override;

private:
	// Keep-world scratch (modes 2/3), keyed by (control name, drag-start frame) so each switch key - even two on one control -
	// carries its own hold-key state. The drag-start frame is supplied by the tracker and is stable across the drag.
	struct FKeepWorldScratch
	{
		bool bDragStartAuthored = false;           // drag started on an authored frame
		TOptional<FTransform> DragStartWorld;      // control's world at the drag-start frame
	};
	TMap<TTuple<FName, FFrameNumber>, FKeepWorldScratch> KeepWorldScratch;
};
