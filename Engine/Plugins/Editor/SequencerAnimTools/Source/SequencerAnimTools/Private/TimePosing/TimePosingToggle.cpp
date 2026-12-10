// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TimePosing/TimePosingToggle.h"

#include "ISequencer.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "Sequencer/EditModeAnimationUtil.h"
#include "TimePosing/Sequencer/TimePosingSequencerExtension.h"

namespace UE::AIE::TimePosing
{
	FTimePosingSequencerExtension* FindActiveSequencerTimePosingExtension()
	{
		const TWeakPtr<ISequencer> WeakSequencer = ::UE::AnimationEditMode::GetSequencer();
		const TSharedPtr<ISequencer> Sequencer = WeakSequencer.IsValid() ? WeakSequencer.Pin() : nullptr;
		if (!Sequencer)
		{
			return nullptr;
		}

		const TSharedPtr<::UE::Sequencer::FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
		if (!ViewModel)
		{
			return nullptr;
		}

		return ViewModel->CastDynamic<FTimePosingSequencerExtension>();
	}

	void ToggleActiveSequencerTimePosing()
	{
		if (FTimePosingSequencerExtension* Ext = FindActiveSequencerTimePosingExtension())
		{
			Ext->SetActive(!Ext->IsActive());
		}
	}

	bool IsActiveSequencerTimePosingActive()
	{
		const FTimePosingSequencerExtension* Ext = FindActiveSequencerTimePosingExtension();
		return Ext != nullptr && Ext->IsActive();
	}

	bool CanToggleActiveSequencerTimePosing()
	{
		return FindActiveSequencerTimePosingExtension() != nullptr;
	}
}
