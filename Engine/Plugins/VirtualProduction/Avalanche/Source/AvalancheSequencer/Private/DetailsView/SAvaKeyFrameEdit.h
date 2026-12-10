// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SKeyEditInterface.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class FAvaSequencer;

namespace UE::Sequencer
{
	class FSequencerSelection;
}

class SAvaKeyFrameEdit : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAvaKeyFrameEdit) {}
		SLATE_ATTRIBUTE(FKeyEditData, KeyEditData)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<FAvaSequencer>& InSequencer);

protected:
	TWeakPtr<FAvaSequencer> AvaSequencerWeak;
	TWeakPtr<UE::Sequencer::FSequencerSelection> SequencerSelectionWeak;

	TAttribute<FKeyEditData> KeyEditData;
};
