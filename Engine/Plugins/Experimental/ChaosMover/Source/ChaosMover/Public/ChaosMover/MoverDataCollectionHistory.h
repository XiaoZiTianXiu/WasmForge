// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MoverTypes.h"

// Ring of data collections indexed by server frame. The frame being simulated writes its own slot (Current) and reads
// the newest earlier frame (Previous). Slots are independent: a replayed frame starts over in its slot.
struct FMoverDataCollectionHistory
{
	CHAOSMOVER_API void Reset(int32 InCapacity);

	// Makes ServerFrame current: its slot is emptied; Previous becomes the newest earlier frame still held.
	CHAOSMOVER_API void BeginFrame(int32 ServerFrame);

	// The current frame's collection (a scratch one before the first BeginFrame).
	CHAOSMOVER_API FMoverDataCollection& Current();
	CHAOSMOVER_API const FMoverDataCollection& Current() const;

	// The newest earlier frame still held, or an empty collection.
	CHAOSMOVER_API const FMoverDataCollection& Previous() const;

	int32 CurrentFrame() const { return CurrentIndex != INDEX_NONE ? Slots[CurrentIndex].ServerFrame : INDEX_NONE; }
	int32 PreviousFrame() const { return PreviousIndex != INDEX_NONE ? Slots[PreviousIndex].ServerFrame : INDEX_NONE; }
	int32 Capacity() const { return Slots.Num(); }

private:
	struct FSlot
	{
		int32 ServerFrame = INDEX_NONE;
		FMoverDataCollection State;
	};

	TArray<FSlot> Slots;
	int32 CurrentIndex = INDEX_NONE;
	int32 PreviousIndex = INDEX_NONE;

	// Returned when there is no such frame
	FMoverDataCollection NoFrame;
};
