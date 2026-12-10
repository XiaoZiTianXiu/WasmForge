// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "NavLogRingBuffer.h"
#include "Algo/Reverse.h"

void FNavLogRingBuffer::Init(int32 InCapacity)
{
	Capacity = FMath::Max(1, InCapacity);
	Storage.Reset();
	Storage.SetNum(Capacity);
	Head = 0; Count = 0; DroppedCount = 0;
}

void FNavLogRingBuffer::Add(FNavLogRecord&& R)
{
	if (Capacity == 0) { Init(2048); }
	if (Count == Capacity) { ++DroppedCount; }
	Storage[Head] = MoveTemp(R);
	Head = (Head + 1) % Capacity;
	Count = FMath::Min(Count + 1, Capacity);
}

void FNavLogRingBuffer::Clear()
{
	Head = 0; Count = 0; DroppedCount = 0;
	for (FNavLogRecord& Rec : Storage) { Rec = FNavLogRecord(); }
}

void FNavLogRingBuffer::GetAllOldestFirst(TArray<FNavLogRecord>& Out) const
{
	Out.Reset(Count);
	if (Count == 0 || Capacity == 0)
	{
		// Nothing to return; also guards the modulo below against Capacity==0
		// (e.g. GetStatus()/queries invoked before StartFocusRecording ever Init()'d the buffer).
		return;
	}
	const int32 Start = (Head - Count + Capacity) % Capacity;
	for (int32 i = 0; i < Count; ++i)
	{
		Out.Add(Storage[(Start + i) % Capacity]);
	}
}

void FNavLogRingBuffer::GetAllNewestFirst(TArray<FNavLogRecord>& Out) const
{
	GetAllOldestFirst(Out);
	Algo::Reverse(Out);
}
