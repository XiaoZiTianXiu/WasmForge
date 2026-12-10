// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "NavLogTypes.h"

class FNavLogRingBuffer
{
public:
	void Init(int32 InCapacity);
	void Add(FNavLogRecord&& R);
	void Clear();
	int32 Num() const { return Count; }
	int32 GetDroppedCount() const { return DroppedCount; }
	void GetAllNewestFirst(TArray<FNavLogRecord>& Out) const;
	void GetAllOldestFirst(TArray<FNavLogRecord>& Out) const;
private:
	TArray<FNavLogRecord> Storage; // size == Capacity
	int32 Capacity = 0;
	int32 Head = 0;   // index of next write
	int32 Count = 0;  // valid entries
	int32 DroppedCount = 0;
};
