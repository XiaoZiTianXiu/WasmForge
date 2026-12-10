// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosMover/MoverDataCollectionHistory.h"

void FMoverDataCollectionHistory::Reset(int32 InCapacity)
{
	Slots.Reset();
	Slots.SetNum(FMath::Max(InCapacity, 1));
	CurrentIndex = INDEX_NONE;
	PreviousIndex = INDEX_NONE;
	NoFrame.Empty();
}

void FMoverDataCollectionHistory::BeginFrame(int32 ServerFrame)
{
	if (Slots.IsEmpty() || ServerFrame < 0)
	{
		return;
	}

	// The newest recorded frame below this one, among the frames whose slot this one does not reuse
	PreviousIndex = INDEX_NONE;
	const int32 OldestCandidate = ServerFrame - Slots.Num() + 1;
	for (int32 Frame = ServerFrame - 1; Frame >= OldestCandidate && Frame >= 0; --Frame)
	{
		const int32 Index = Frame % Slots.Num();
		if (Slots[Index].ServerFrame == Frame)
		{
			PreviousIndex = Index;
			break;
		}
	}

	CurrentIndex = ServerFrame % Slots.Num();
	FSlot& Slot = Slots[CurrentIndex];
	Slot.ServerFrame = ServerFrame;
	Slot.State.Empty();
	NoFrame.Empty();
}

FMoverDataCollection& FMoverDataCollectionHistory::Current()
{
	return CurrentIndex != INDEX_NONE ? Slots[CurrentIndex].State : NoFrame;
}

const FMoverDataCollection& FMoverDataCollectionHistory::Current() const
{
	return CurrentIndex != INDEX_NONE ? Slots[CurrentIndex].State : NoFrame;
}

const FMoverDataCollection& FMoverDataCollectionHistory::Previous() const
{
	return PreviousIndex != INDEX_NONE ? Slots[PreviousIndex].State : NoFrame;
}
