// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TypedElementDatabaseScratchBuffer.h"

namespace UE::Editor::DataStorage
{
	FScratchBuffer::FScratchBuffer()
		: CurrentAllocator(&Allocators[0])
		, PreviousAllocator(&Allocators[1])
		, LeastRecentAllocator(&Allocators[2])
	{
	}

	void* FScratchBuffer::AllocateUninitialized(SIZE_T Size, uint32 Alignment)
	{
		return CurrentAllocator.load()->Malloc(Size, Alignment);
	}

	void* FScratchBuffer::AllocateZeroInitialized(SIZE_T Size, uint32 Alignment)
	{
		return CurrentAllocator.load()->MallocAndMemset(Size, Alignment, 0);
	}

	void FScratchBuffer::BatchDelete()
	{
		MemoryAllocator* Current = CurrentAllocator.exchange(LeastRecentAllocator);
		LeastRecentAllocator = PreviousAllocator;
		PreviousAllocator = Current;
		LeastRecentAllocator->BulkDelete();
	}
} // namespace UE::Editor::DataStorage
