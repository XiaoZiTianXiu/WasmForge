// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/UnrealMemory.h"

#include "riglogic/RigLogic.h"

class FMemoryResource : public rl4::MemoryResource
{
public:
	void* allocate(std::size_t size, std::size_t alignment) override
	{
		return FMemory::Malloc(size, alignment);
	}

	void deallocate(void* ptr, std::size_t size, std::size_t alignment) override
	{
		FMemory::Free(ptr);
	}

	static TSharedPtr<FMemoryResource> SharedInstance()
	{
		static TSharedPtr<FMemoryResource> MemoryResource = MakeShared<FMemoryResource>();
		return MemoryResource;
	}

	static MemoryResource* Instance()
	{
		return SharedInstance().Get();
	}

};
