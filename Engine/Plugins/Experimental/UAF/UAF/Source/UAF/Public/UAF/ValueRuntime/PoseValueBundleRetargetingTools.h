// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"

#define UE_API UAF_API

class USkeletalMesh;
struct FAnimNextGraphLODPose;

namespace UE::UAF
{
	template <typename AllocatorType, typename SetAllocator>
	struct TReferencePose;
	using FReferencePose = TReferencePose<FDefaultAllocator, FDefaultSetAllocator>;

	/**
	 * FPoseValueBundleRetargetData
	 *
	 * Cached per-bone pairs for translation retargeting a pose value bundle.
	 * Built once per source/target pairing, applied every evaluation.
	 * Bones are bucketed by their translation retarget mode with all constant work precomputed.
	 * Bones whose bind orientation differs additionally get a rotation space correction.
	 * Bones needing no fixup are not stored. Entries are stored in ascending bone index order.
	 */
	struct FPoseValueBundleRetargetData
	{
		// Bind orientation correction: Rotation' = ParentDelta * Rotation * LocalDelta.
		// The translation is rotated along (Translation' = ParentDelta.Rotate(Translation)) unless
		// bRotateTranslation is false, which Skeleton-mode bones use because their translation is
		// replaced by the target bind translation afterwards (see FSkeletonEntry).
		// For additive poses LocalDelta is replaced by ParentDelta.Inverse() (the rest pose terms cancel out)
		struct FRotationEntry
		{
			int32 BoneIndex = INDEX_NONE;
			bool bRotateTranslation = true;
			FQuat ParentDelta = FQuat::Identity;
			FQuat LocalDelta = FQuat::Identity;
		};

		// Skeleton mode: The bone uses the target bind pose translation
		struct FSkeletonEntry
		{
			int32 BoneIndex = INDEX_NONE;
			FVector TargetBindTranslation = FVector::ZeroVector;
		};

		// AnimationScaled mode: Scale the translation by the target/source bind length ratio
		struct FAnimScaleEntry
		{
			int32 BoneIndex = INDEX_NONE;
			FVector::FReal Ratio = 1.0;
		};

		// AnimationRelative mode: Apply the source-to-target bind pose delta as an additive
		struct FAnimRelativeEntry
		{
			int32 BoneIndex = INDEX_NONE;
			FQuat DeltaRotation = FQuat::Identity;
			FVector DeltaTranslation = FVector::ZeroVector;
			FVector DeltaScale = FVector::OneVector;
		};

		// OrientAndScale mode: Rotate and scale the animated translation onto the target bind direction
		struct FOrientAndScaleEntry
		{
			int32 BoneIndex = INDEX_NONE;
			FQuat DeltaRotation = FQuat::Identity;
			FVector::FReal Scale = 1.0;
			FVector SourceBindTranslation = FVector::ZeroVector;
			FVector TargetBindTranslation = FVector::ZeroVector;
		};

		TArray<FRotationEntry> RotationEntries;
		TArray<FSkeletonEntry> SkeletonEntries;
		TArray<FAnimScaleEntry> AnimScaleEntries;
		TArray<FAnimRelativeEntry> AnimRelativeEntries;
		TArray<FOrientAndScaleEntry> OrientAndScaleEntries;

		// The source/target pairing this data was built for, used for cache validation
		const void* SourceId = nullptr;
		TWeakObjectPtr<const USkeletalMesh> SourceMesh;

		// The serial number of the source reference pose, which changes when the registry updates its skeleton bone indices in place.
		// The entries hold the retarget modes of the source skeleton bones.
		uint32 SourceRefPoseSerialNumber = 0;

		// Null until this data has been built
		const FNamedSetSchema* TargetNamedSet = nullptr;

		// Returns whether this data was built for the specified source/target pairing
		[[nodiscard]] UE_API bool IsBuiltFor(const FReferencePose& InSourceRefPose, const FNamedSetSchema& InTargetNamedSet) const;

		// Returns whether this data was built for the specified source/target named set pairing
		[[nodiscard]] UE_API bool IsBuiltFor(const FNamedSetSchema& InSourceNamedSet, const FNamedSetSchema& InTargetNamedSet) const;

		UE_API void Reset();
	};

	/**
	 * FPoseValueBundleRetargetingTools
	 *
	 * Translation retargeting for pose value bundles. The value bundle counterpart of FRetargetingTools.
	 * The target named set provides the bind pose and per-bone retarget modes (baked defaults),
	 * the source provides its bind pose. Bones are joined by name.
	 * Despite the name, retargeting also touches rotation and scale: every bone whose bind
	 * orientation differs gets a rotation space correction, and AnimationRelative bones apply the
	 * bind pose delta to all three components.
	 */
	class FPoseValueBundleRetargetingTools
	{
	public:
		/**
		 * Build cached retargeting pairs from a source reference pose to a target named set.
		 * @param SourceRefPose     Bind pose of the skeleton the input pose was authored on.
		 * @param TargetNamedSet    Named set of the system the pose is retargeted into.
		 * @param OutData           Receives the per-mode retargeting pairs.
		 */
		static UE_API void BuildRetargetData(
			const FReferencePose& SourceRefPose,
			const FNamedSetSchema& TargetNamedSet,
			FPoseValueBundleRetargetData& OutData);

		/**
		 * Build cached retargeting pairs from a source named set's default transforms to a target named set.
		 * Source retarget-mode deference through a compatible skeleton is unsupported because a named set has no skeleton asset.
		 * @param SourceNamedSet    Named set providing the source default transforms.
		 * @param TargetNamedSet    Named set of the system the pose is retargeted into.
		 * @param OutData           Receives the per-mode retargeting pairs.
		 */
		static UE_API void BuildRetargetData(
			const FNamedSetSchema& SourceNamedSet,
			const FNamedSetSchema& TargetNamedSet,
			FPoseValueBundleRetargetData& OutData);

		/**
		 * Retargets original LOD bones into the target pose.
		 * @param RetargetData     Pairs built by BuildRetargetData.
		 * @param SourcePose       Original source LOD pose.
		 * @param TargetRefPose    Target bind pose and LOD mapping.
		 * @param OutPose          Receives corrected bones. Must contain target defaults.
		 * @return False if the input is unsupported, leaving OutPose unchanged.
		 */
		static UE_API bool RetargetTranslation(
			const FPoseValueBundleRetargetData& RetargetData,
			const FAnimNextGraphLODPose& SourcePose,
			const FReferencePose& TargetRefPose,
			FPoseValueBundle& OutPose);

		/**
		 * Translation retarget a pose in place.
		 * The pose must use the target named set the data was built for.
		 * Modifies translation, and additionally rotation and scale where the cached entries
		 * carry a rotation space correction or an AnimationRelative bind pose delta.
		 * @param RetargetData      Pairs built by BuildRetargetData.
		 * @param bIsAdditive       True when the pose holds additive deltas rather than an absolute pose.
		 * @param InOutPose         Pose to retarget in place.
		 */
		static UE_API void RetargetTranslation(
			const FPoseValueBundleRetargetData& RetargetData,
			bool bIsAdditive,
			FPoseValueBundle& InOutPose);
	};
}

#undef UE_API
