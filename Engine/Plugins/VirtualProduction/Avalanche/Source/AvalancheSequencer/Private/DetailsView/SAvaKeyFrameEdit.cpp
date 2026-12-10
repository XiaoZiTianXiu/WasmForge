// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SAvaKeyFrameEdit.h"
#include "AvaSequencer.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/Layout/SScrollBox.h"

using namespace UE::Sequencer;

#define LOCTEXT_NAMESPACE "SAvaKeyFrameEdit"

void SAvaKeyFrameEdit::Construct(const FArguments& InArgs, const TSharedRef<FAvaSequencer>& InAvaSequencer)
{
	AvaSequencerWeak = InAvaSequencer;
	KeyEditData = InArgs._KeyEditData;

	const TSharedPtr<ISequencer> Sequencer = InAvaSequencer->GetSequencerPtr();
	if (!Sequencer.IsValid())
	{
		return;
	}

	if (const TSharedPtr<FSequencerEditorViewModel> SequencerViewModel = Sequencer->GetViewModel())
	{
		SequencerSelectionWeak = SequencerViewModel->GetSelection();
	}

	const TSharedPtr<FAvaSequencer> AvaSequencer = AvaSequencerWeak.Pin();

	ChildSlot
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			.AutoSize()
			.HAlign(HAlign_Fill)
			[
				SNew(SKeyEditInterface, Sequencer.ToSharedRef())
				.EditData(KeyEditData)
			]
		];
}

#undef LOCTEXT_NAMESPACE
