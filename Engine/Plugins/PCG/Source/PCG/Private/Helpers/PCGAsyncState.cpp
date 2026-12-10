// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Helpers/PCGAsyncState.h"

#include "HAL/PlatformTime.h"

bool FPCGAsyncState::ShouldStop() const
{
	return FPlatformTime::Seconds() > EndTime;
}

void FPCGAsyncState::Reset()
{
	AsyncCurrentWriteIndex = 0;
	TasksChunksStartEnd.Reset();
	CurrentChunkToCollapse = 0;
	ChunkToNumElementsWrittenMap.Reset();
	InitialNumIterations = 0;

	bStarted = false;
}
