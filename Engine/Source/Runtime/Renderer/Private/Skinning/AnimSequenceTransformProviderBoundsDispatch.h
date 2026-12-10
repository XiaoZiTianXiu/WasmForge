// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"

namespace UE::AnimSequenceTransformProvider
{
	/** One dispatch of a bounds bucket: requests [FirstRequest, FirstRequest + NumRequests) in NumGroups thread groups. */
	struct FBoundsDispatchChunk
	{
		uint32 FirstRequest = 0;
		uint32 NumRequests = 0;
		uint32 NumGroups = 0;
	};

	using FBoundsDispatchChunks = TArray<FBoundsDispatchChunk, TInlineAllocator<1>>;

	/** Splits NumRequests requests, InstancesPerGroup per thread group, into dispatches of at most MaxGroupsPerDispatch groups. */
	inline FBoundsDispatchChunks SplitBoundsDispatch(uint32 NumRequests, uint32 InstancesPerGroup, uint32 MaxGroupsPerDispatch)
	{
		check(InstancesPerGroup > 0u && MaxGroupsPerDispatch > 0u);

		const uint64 MaxRequestsPerDispatch = static_cast<uint64>(InstancesPerGroup) * MaxGroupsPerDispatch;
		const uint32 RequestsPerDispatch = static_cast<uint32>(FMath::Min<uint64>(MaxRequestsPerDispatch, MAX_uint32));

		FBoundsDispatchChunks Chunks;
		uint32 FirstRequest = 0;
		while (FirstRequest < NumRequests)
		{
			FBoundsDispatchChunk& Chunk = Chunks.AddDefaulted_GetRef();
			Chunk.FirstRequest = FirstRequest;
			Chunk.NumRequests = FMath::Min(RequestsPerDispatch, NumRequests - FirstRequest);
			Chunk.NumGroups = FMath::DivideAndRoundUp(Chunk.NumRequests, InstancesPerGroup);
			FirstRequest += Chunk.NumRequests;
		}
		return Chunks;
	}
}
