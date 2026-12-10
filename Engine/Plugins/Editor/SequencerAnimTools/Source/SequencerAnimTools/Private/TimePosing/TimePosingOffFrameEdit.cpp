// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TimePosing/TimePosingOffFrameEdit.h"

#include "ISequencer.h"
#include "ScopedTransaction.h"
#include "TimePosing/Sequencer/TimePosingSequencerExtension.h"

#define LOCTEXT_NAMESPACE "TimePosingOffFrameEdit"

namespace UE::AIE::TimePosing
{
	FTimePosingOffFrameEditScope::FTimePosingOffFrameEditScope(const TSharedPtr<ISequencer>& InSequencer, TConstArrayView<FFrameNumber> InEditFrames)
		: WeakSequencer(InSequencer)
	{
		FTimePosingSequencerExtension* Extension = FTimePosingSequencerExtension::FindActive(InSequencer);
		if (!Extension)
		{
			return;
		}

		bBegun = true;
		Generation = Extension->GetViewportInteractor().GetOffFrameEditGeneration();
		if (Extension->GetViewportInteractor().BeginOffFrameEdit(InEditFrames))
		{
			// Only when a spread can happen: wraps (or joins) the interaction's transaction so the edit and spread undo together.
			Transaction = MakeUnique<FScopedTransaction>(LOCTEXT("TimePosingOffFrameEdit", "Time Posing"));
		}
	}

	void FTimePosingOffFrameEditScope::Cancel()
	{
		if (bBegun)
		{
			bBegun = false;
			if (FTimePosingSequencerExtension* Extension = FTimePosingSequencerExtension::FindActive(WeakSequencer.Pin()))
			{
				Extension->GetViewportInteractor().EndOffFrameEdit(Generation, /*bInSpread=*/ false);
			}
		}
		Transaction.Reset();
	}

	FTimePosingOffFrameEditScope::~FTimePosingOffFrameEditScope()
	{
		if (bBegun)
		{
			if (FTimePosingSequencerExtension* Extension = FTimePosingSequencerExtension::FindActive(WeakSequencer.Pin()))
			{
				Extension->GetViewportInteractor().EndOffFrameEdit(Generation);
			}
		}
		Transaction.Reset();
	}
}

#undef LOCTEXT_NAMESPACE
