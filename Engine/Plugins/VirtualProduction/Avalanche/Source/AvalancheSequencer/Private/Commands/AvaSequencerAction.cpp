// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaSequencerAction.h"
#include "AvaSequencer.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"

TSharedPtr<UE::Sequencer::FSequencerSelection> FAvaSequencerAction::GetSequencerSelection() const
{
	using namespace UE::Sequencer;

	TSharedPtr<ISequencer> Sequencer = Owner.GetSequencerPtr();
	if (!Sequencer.IsValid())
	{
		return nullptr;
	}

	if (TSharedPtr<FSequencerEditorViewModel> EditorViewModel = Sequencer->GetViewModel())
	{
		return EditorViewModel->GetSelection();
	}

	return nullptr;
}
