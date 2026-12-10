// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FAvaSequencer;
class FUICommandList;

namespace UE::Sequencer
{
	class FSequencerSelection;
}

class FAvaSequencerAction : public TSharedFromThis<FAvaSequencerAction>
{
public:
	explicit FAvaSequencerAction(FAvaSequencer& InOwner)
		: Owner(InOwner)
	{
	}

	virtual ~FAvaSequencerAction() = default;

	virtual void MapAction(const TSharedRef<FUICommandList>& InCommandList) = 0;

	virtual void OnSequencerCreated() {}

	virtual void OnSequencerClosed() {}

protected:
	/** Utility function to directly retrieve the Sequencer Selection from the Owner Ava Sequencer */
	TSharedPtr<UE::Sequencer::FSequencerSelection> GetSequencerSelection() const;

	FAvaSequencer& Owner;
}; 
