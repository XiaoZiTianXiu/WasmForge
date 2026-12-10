// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "Templates/SharedPointer.h"
#include "UObject/ObjectKey.h"
#include "UObject/WeakObjectPtr.h"

#define UE_API ANIMGENOFFLINE_API

struct FDebugDrawer;
class FPrimitiveDrawInterface;
class ISequencer;
class UAnimGenOfflineGeneratorSection;
class USkeletalMesh;

namespace UE::AnimGenOffline
{
	struct FAnimGenOfflineRetargetPair;

	/**
	 * Value identity of the retarget pair an overlay cache was built from. The pair itself lives in a
	 * cache that is free to drop and rebuild it, so its address cannot key the cache: a reused
	 * allocation would read as unchanged and keep a stale overlay. Object keys carry a serial number,
	 * so a rebuilt retargeter never compares equal to a freed one at the same address.
	 */
	struct FRetargetPairKey
	{
		FObjectKey GenerationIKRig;
		FObjectKey CharacterIKRig;
		FObjectKey ForwardRetargeter;
		FObjectKey ReverseRetargeter;
		FName GenerationTemplateName;
		FName CharacterTemplateName;

		// Set once a pair was resolved at all, so no pair and an uncharacterized pair stay distinct.
		bool bHasPair = false;

		// False while the pair carries a characterization failure, which changes what the overlay draws.
		bool bIsValid = false;

		bool operator==(const FRetargetPairKey& Other) const
		{
			return GenerationIKRig == Other.GenerationIKRig
				&& CharacterIKRig == Other.CharacterIKRig
				&& ForwardRetargeter == Other.ForwardRetargeter
				&& ReverseRetargeter == Other.ReverseRetargeter
				&& GenerationTemplateName == Other.GenerationTemplateName
				&& CharacterTemplateName == Other.CharacterTemplateName
				&& bHasPair == Other.bHasPair
				&& bIsValid == Other.bIsValid;
		}

		bool operator!=(const FRetargetPairKey& Other) const
		{
			return !(*this == Other);
		}
	};

	// Identity of Pair as a value the overlay caches can compare. A null pair yields a default key.
	UE_API FRetargetPairKey MakeRetargetPairKey(const FAnimGenOfflineRetargetPair* Pair);

	// Reusable scratch buffers for DrawTargetPoseDebugData. Keep one on the persistent caller and pass
	// it in so the per-frame draw reuses the allocations instead of reallocating every frame.
	struct FTargetPoseDrawScratch
	{
		TArray<FVector> BoneLocations;
		TArray<FQuat4f> BoneRotations;

		// Bones to draw: only those influencing the rendered mesh, so unskinned helpers such as IK target
		// bones stay hidden. BoneParents stays full size and is indexed by reference skeleton bone index.
		TArray<int32> BoneIndices;
		TArray<int32> BoneParents;

		// Bone index of each effector the bound generator authors, cached alongside the topology below.
		// Effectors the generator does not author, or whose bone the skeleton lacks, are left out.
		TArray<TPair<EAnimGenOfflineEffector, int32>> EffectorBones;

		// Skeletal mesh the cached BoneIndices and BoneParents were built from. Two skeletons can share
		// a bone count yet differ in topology, so the cache keys on mesh identity, not just count.
		TWeakObjectPtr<const USkeletalMesh> CachedSkeletalMesh;

		// Identity of the retarget pair the effector bones were resolved through. A pair swap changes
		// what ResolveCharacterBoneName answers, so it invalidates the cache alongside the mesh.
		FRetargetPairKey CachedRetargetPair;
	};

	// Draw the captured target poses as ghost skeletons with markers on constrained effector bones in UE world space.
	// A valid Sequencer resolves the skeleton, and ghosts emit clickable hit proxies.
	UE_API void DrawTargetPoseDebugData(const FDebugDrawer& Drawer,
	                                    FPrimitiveDrawInterface* PDI,
	                                    const FAnimGenOfflineTargetPoseData& Data,
	                                    UAnimGenOfflineGeneratorSection& Section,
	                                    const TSharedPtr<ISequencer>& Sequencer,
	                                    FTargetPoseDrawScratch& Scratch);

	// Draw the target-transform markers (heading arrow inside a circle plus a fat center point) in UE world
	// space, linked in timeline key order by a path that starts at the bound actor's section-start position.
	// Markers emit clickable hit proxies, and the keyframe matching SelectedKeyTick draws highlighted.
	UE_API void DrawTargetTransformMarkers(const FDebugDrawer& Drawer,
	                                       FPrimitiveDrawInterface* PDI,
	                                       const FAnimGenOfflineTargetPoseData& Data,
	                                       UAnimGenOfflineGeneratorSection& Section,
	                                       const TSharedPtr<ISequencer>& Sequencer,
	                                       const TOptional<FFrameNumber>& SelectedKeyTick);

	// Reusable buffers and cache for DrawRetargetDebugData. Reverse-retargeting every keyframe runs the
	// IK retarget processor, far too slow for a per-frame draw, so the result is cached until invalidated.
	struct FRetargetDebugDrawScratch
	{
		// Constraints as the model received them, on the generation skeleton in UE world space.
		FAnimGenOfflineTargetPoseData GenerationSpaceData;

		// Parent index per bone of the generation skeleton, parallel to GenerationSpaceData.BoneNames.
		TArray<int32> GenerationBoneParents;
		TArray<int32> GenerationBoneIndices;

		// Parent index per bone of the generated frame data, which carries its own bone list.
		TArray<int32> FrameDataBoneParents;
		TArray<int32> FrameDataBoneIndices;

		// The constraints taken back onto the character through the forward retargeter, so the pair's round
		// trip is measurable: anywhere this leaves the captured pose is error the retargeters introduced.
		FAnimGenOfflineTargetPoseData RoundTripData;

		// Parent index per bone of the character skeleton, parallel to RoundTripData.BoneNames.
		TArray<int32> RoundTripBoneParents;
		TArray<int32> RoundTripBoneIndices;

		TArray<FVector> BoneLocations;
		TArray<FQuat4f> BoneRotations;
		TArray<FTransform> ComponentTransforms;

		TWeakObjectPtr<const USkeletalMesh> CachedGenerationMesh;
		TWeakObjectPtr<const UAnimGenOfflineGeneratorSection> CachedSection;

		// Identity of the retarget pair the cache was built from. A rebuilt or invalidated pair, such as
		// after a mesh or retarget change, carries other retargeters and rebuilds the overlay.
		FRetargetPairKey CachedRetargetPair;

		// Set when the cache must be rebuilt, either because the captured poses changed or because this
		// scratch has not been filled yet.
		bool bNeedsRefresh = true;

		void Invalidate()
		{
			bNeedsRefresh = true;
		}
	};

	// Draw the retarget debugging overlays in UE world space: the constraints the model received on the
	// generation skeleton, its raw generated pose at those frames, and the constraints carried back onto the
	// character. That round trip leaving the captured pose is retarget error no model accuracy can recover.
	UE_API void DrawRetargetDebugData(const FDebugDrawer& Drawer,
	                                  UAnimGenOfflineGeneratorSection& Section,
	                                  const TSharedPtr<ISequencer>& Sequencer,
	                                  FRetargetDebugDrawScratch& Scratch);
}

#undef UE_API
