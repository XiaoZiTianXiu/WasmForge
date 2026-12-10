// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RemapPoseData.h"
#include "ReferencePose.h"
#include "Async/SharedMutex.h"
#include "UObject/ObjectKey.h"

#define UE_API UAF_API

namespace UE::UAF
{

/**
 * Shared pool for FRemapPoseData instances, keyed by (source, target) reference pose pairs.
 * Avoids per-node caching and provides fast lookup with minimal locking.
 * Uses a shared mutex: lookups take a shared lock, and an exclusive lock is only taken when a new pair is first encountered or needs to be reinited.
 */
class FRemapPoseDataPool
{
public:
	/** Access the singleton pool instance. */
	static UE_API FRemapPoseDataPool& Get();

	/**
	 * Returns true if the source and target reference poses refer to different skeletons, meaning a copy between them requires remapping.
	 * This is a cheap reference pose pointer comparison, no locking or pool access.
	 */
	[[nodiscard]] static bool NeedsRemapping(const FReferencePose& InSourceRefPose, const FReferencePose& InTargetRefPose)
	{
		return &InSourceRefPose != &InTargetRefPose;
	}

	/**
	 * Get or create remap data for a source->target reference pose pair.
	 * On first access for a given pair, FRemapPoseData::Reinit() is called to build the bone mapping. Subsequent calls with the same pair return the cached data.
	 * If the skeletal mesh or the serial number of either reference pose changed since the last Reinit, the data is refreshed.
	 * Thread safety notes: GetRemapData() returns a reference to the cached FRemapPoseData. The read lock is released before the reference is used by the caller. This is safe because:
	 *   1. GarbageCollect() only runs from FDataRegistry::HandlePostGarbageCollect, which executes on the game thread between frames and never during animation evaluation.
	 *   2. ShouldReinit() returns true when the address, the skeletal mesh or the serial number of a reference pose changed.
	 *      FDataRegistry changes the serial number in place only at the start of a frame, when no evaluation runs.
	 *      A new pose can take the address of a freed pose mid-frame.
	 *      No evaluation still uses the freed pose, so no caller still uses its remap data.
	 *   3. All animation evaluation completes within a single frame before GC can run. Therefore, returned references remain valid for the duration of their use during evaluation.
	 * Do not dereference the pool key except in GetRemapData(), where both poses are known to be alive.
	 */
	UE_API const FRemapPoseData& GetRemapData(const FReferencePose& InSourceRefPose, const FReferencePose& InTargetRefPose);

	/** Drop entries whose mesh or component has been destroyed. Call from GC. */
	UE_API void GarbageCollect();

private:
	/** One side of a remap pair. Address is identity. Object keys let GC decide staleness without reading freed pose memory. */
	struct FRefPoseKey
	{
		const FReferencePose* RefPose = nullptr;
		TObjectKey<const USkeletalMeshComponent> SkeletalMeshComponent;
		TObjectKey<const USkeletalMesh> SkeletalMesh;

		explicit FRefPoseKey(const FReferencePose& InRefPose);

		/** True if the mesh or component this pose came from no longer exists. Does not read RefPose. */
		bool IsStale() const;

		bool operator==(const FRefPoseKey& Other) const
		{
			return RefPose == Other.RefPose && SkeletalMeshComponent == Other.SkeletalMeshComponent && SkeletalMesh == Other.SkeletalMesh;
		}


		friend uint32 GetTypeHash(const FRefPoseKey& Key)
		{
			return HashCombine(PointerHash(Key.RefPose), HashCombine(GetTypeHash(Key.SkeletalMeshComponent), GetTypeHash(Key.SkeletalMesh)));
		}
	};

	struct FRefPosePair
	{
		FRefPoseKey Source;
		FRefPoseKey Target;

		bool operator==(const FRefPosePair& Other) const
		{
			return Source == Other.Source && Target == Other.Target;
		}

		friend uint32 GetTypeHash(const FRefPosePair& Pair)
		{
			return HashCombine(GetTypeHash(Pair.Source), GetTypeHash(Pair.Target));
		}
	};

	TMap<FRefPosePair, TUniquePtr<FRemapPoseData>> Pool;
	mutable UE::FSharedMutex PoolLock;
};

} // namespace UE::UAF

#undef UE_API
