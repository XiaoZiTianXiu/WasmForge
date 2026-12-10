// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MVVM/Selection/SequencerCoreSelectionTypes.h"
#include "MVVM/Selection/SequencerCoreSelection.h"

namespace UE::Sequencer
{

void FSelectionBase::Empty()
{
	FSelectionEventSuppressor SuppressEvents(Owner);
	EmptyImpl();
}

void FSelectionBase::ReportChanges(bool bInSelectionChanged)
{
	if (Owner)
	{
		if (bInSelectionChanged && !bSelectionChanged)
		{
			Owner->PreSelectionSetChangeEvent(this);
		}
		bSelectionChanged |= bInSelectionChanged;
	}
}

} // namespace UE::Sequencer