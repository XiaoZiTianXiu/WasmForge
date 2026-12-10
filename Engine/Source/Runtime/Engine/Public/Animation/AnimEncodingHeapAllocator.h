// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainerAllocationPolicies.h"

/**
 * Heap allocator for animation decompression codec that want to avoid range checks for performance reasons.
 */
class FAnimEncodingHeapAllocator : public FHeapAllocator
{
public:
	/** Don't want to lose performance on range checks in performance-critical animation decompression code. */
	enum { RequireRangeCheck = false };
};
