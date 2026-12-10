// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ReferencePose.h"
#include "LODPose.h"
#include "Animation/AnimCurveTypes.h"
#include "Animation/AttributesRuntime.h"

#define UE_API UAFANIMGRAPH_API

struct FCompactPose;
struct FCompressedAnimSequence;
struct FAnimExtractContext;
struct FAnimSequenceDecompressionContext;
struct FRootMotionReset;
class UAnimSequence;
class USkeleton;

namespace UE::UAF
{
	class FNamedSetSchema;
	class FValueBundle;

class FDecompressionTools
{
public:
	// Returns whether decompression should use raw data or not
	static UE_API bool ShouldUseRawData(const UAnimSequence* AnimSequence, const FAnimExtractContext& ExtractionContext);

	// Extracted from UAnimSequence
	// Extracts Animation Data from the provided AnimSequence, using AnimExtractContext extraction parameters
	static UE_API void GetAnimationPose(const UAnimSequence* AnimSequence, const FAnimExtractContext& ExtractionContext, FLODPose& OutAnimationPoseData, bool bForceUseRawData = false);
	static UE_API void GetAnimationPose(const UAnimSequence* AnimSequence, const FAnimExtractContext& ExtractionContext, const USkeleton* TargetSkeleton, FValueBundle& OutCollection, bool bForceUseRawData = false);

	/**
	 * Extracts into a value bundle, optionally leaving the root bone animated even when the anim
	 * sequence has Force Root Lock enabled. Pass true for bSuppressForceRootLock only when the caller
	 * takes over root bone handling and pins the root itself.
	 */
	static UE_API void GetAnimationPose(
		const UAnimSequence* AnimSequence,
		const FAnimExtractContext& ExtractionContext,
		const USkeleton* TargetSkeleton,
		FValueBundle& OutCollection,
		bool bForceUseRawData,
		bool bSuppressForceRootLock);

	/**
	 * Extracts a pose, optionally leaving the root bone animated even when the anim sequence has
	 * Force Root Lock enabled. Pass true for bSuppressForceRootLock only when the caller takes over
	 * root bone handling and pins the root itself.
	 */
	static UE_API void GetAnimationPose(
		const UAnimSequence* AnimSequence,
		const FAnimExtractContext& ExtractionContext,
		FLODPose& OutAnimationPoseData,
		bool bForceUseRawData,
		bool bSuppressForceRootLock);

	/**
	* Get Bone Transform of the Time given, relative to Parent for all RequiredBones
	* This returns different transform based on additive or not. Or what kind of additive.
	*/
	static UE_API void GetBonePose(const UAnimSequence* AnimSequence, const FAnimExtractContext& ExtractionContext, FLODPose& OutAnimationPoseData, bool bForceUseRawData = false);

	static UE_API void GetBonePose_Additive(const UAnimSequence* AnimSequence, const FAnimExtractContext& ExtractionContext, FLODPose& OutAnimationPoseData);
	static UE_API void GetBonePose_AdditiveMeshRotationOnly(const UAnimSequence* AnimSequence, const FAnimExtractContext& ExtractionContext, FLODPose& OutAnimationPoseData);

	static UE_API void GetAnimationCurves(const UAnimSequence* AnimSequence, const FAnimExtractContext& ExtractionContext, FBlendedCurve& OutCurves, bool bForceUseRawData = false);
	static UE_API void GetAnimationCurves(const UAnimSequence* AnimSequence, const FAnimExtractContext& ExtractionContext, FValueBundle& OutCollection, bool bForceUseRawData = false);

	static UE_API void GetAnimationAttributes(const UAnimSequence* AnimSequence, const FAnimExtractContext& ExtractionContext, const FReferencePose& RefPose, UE::Anim::FStackAttributeContainer& OutAttributes, bool bForceUseRawData = false);
	static UE_API void GetAnimationAttributes(const UAnimSequence* AnimSequence, const FAnimExtractContext& ExtractionContext, const FNamedSetSchema& NamedSet, FValueBundle& OutCollection, bool bForceUseRawData = false);

	// Decompress and retarget animation data using provided RetargetTransforms
	static UE_API void DecompressPose(FLODPose& OutAnimationPoseData,
		const FCompressedAnimSequence& CompressedData,
		const FAnimExtractContext& ExtractionContext,
		FAnimSequenceDecompressionContext& DecompressionContext,
		const TArray<FTransform>& RetargetTransforms,
		const FRootMotionReset& RootMotionReset);

	// Decompress and retarget animation data
	static UE_API void DecompressPose(FLODPose& OutAnimationPoseData,
		const FCompressedAnimSequence& CompressedData,
		const FAnimExtractContext& ExtractionContext,
		FAnimSequenceDecompressionContext& DecompressionContext,
		FName RetargetSource,
		const FRootMotionReset& RootMotionReset);

private:

	static void GetBonePose(
		const UAnimSequence* AnimSequence,
		const FAnimExtractContext& ExtractionContext,
		FLODPose& OutAnimationPoseData,
		bool bForceUseRawData,
		bool bSuppressForceRootLock);
};

} // end namespace UE::UAF

#undef UE_API
