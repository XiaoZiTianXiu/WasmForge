// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MVVM/ViewModels/TrackAreaViewModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "ISequencerModule.h"

class FMenuBuilder;
class ISequencer;

namespace UE
{
namespace Sequencer
{

class STrackAreaView;

class FSequencerTrackAreaViewModel
	: public FTrackAreaViewModel
{
public:

	UE_SEQUENCER_DECLARE_CASTABLE(FSequencerTrackAreaViewModel, FTrackAreaViewModel);

	FSequencerTrackAreaViewModel(TSharedRef<ISequencer> InSequencer);

	void InitializeDefaultEditTools(UE::Sequencer::STrackAreaView& InTrackArea);

	virtual FFrameRate GetTickResolution() const override;
	virtual TRange<double> GetViewRange() const override;

private:

	TWeakPtr<ISequencer> WeakSequencer;
};

} // namespace Sequencer
} // namespace UE

