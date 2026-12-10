// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimEncoding.h"
#include "Animation/AnimEnums.h"

namespace UE::Anim
{

/*
 * Struct containing the generated pairs to decompress a Pose, with the output atoms arranged in separate arrays
 */
struct FAnimPoseDecompressionData
{
	// UAF FLODPose format
	FAnimPoseDecompressionData(const BoneTrackArray& InRotationPairs
			, const BoneTrackArray& InTranslationPairs
			, const BoneTrackArray& InScalePairs
			, TArrayView<FQuat>& InOutAtomRotations
			, TArrayView<FVector>& InOutAtomTranslations
			, TArrayView<FVector>& InOutAtomScales3D)
		: RotationPairs(InRotationPairs)
		, TranslationPairs(InTranslationPairs)
		, ScalePairs(InScalePairs)
		, OutAtomRotations(InOutAtomRotations)
		, OutAtomTranslations(InOutAtomTranslations)
		, OutAtomScales3D(InOutAtomScales3D)
		, PoseBufferData(nullptr)
		, NumBones(InOutAtomRotations.Num())
		, PoseFormat(EAnimationPoseFormatType::UAF)
	{}

	FAnimPoseDecompressionData(
			const BoneTrackArray& InRotationPairs,
			const BoneTrackArray& InTranslationPairs,
			const BoneTrackArray& InScalePairs,
			uint8* InPoseBufferData,
			uint32 InNumBones,
			EAnimationPoseFormatType InPoseFormat)
		: RotationPairs(InRotationPairs)
		, TranslationPairs(InTranslationPairs)
		, ScalePairs(InScalePairs)
		, OutAtomRotations(FAnimPoseDecompressionData::GetDummyQuatView())
		, OutAtomTranslations(FAnimPoseDecompressionData::GetDummyVectorView())
		, OutAtomScales3D(FAnimPoseDecompressionData::GetDummyVectorView())
		, PoseBufferData(InPoseBufferData)
		, NumBones(InNumBones)
		, PoseFormat(InPoseFormat)
	{}

	const BoneTrackArray& GetRotationPairs() const
	{
		return RotationPairs;
	}
	const BoneTrackArray& GetTranslationPairs() const
	{
		return TranslationPairs;
	}
	const BoneTrackArray& GetScalePairs() const
	{
		return ScalePairs;
	}

	// Old UAF pose format
	TArrayView<FQuat>& GetOutAtomRotations() const
	{
		return OutAtomRotations;
	}
	TArrayView<FVector>& GetOutAtomTranslations() const
	{
		return OutAtomTranslations;
	}
	TArrayView<FVector>& GetOutAtomScales3D() const
	{
		return OutAtomScales3D;
	}

	// Returns a raw pointer to the pose buffer data
	// For the AnimBP pose format, this is: FTransform*
	// For the UAF pose format (FPoseValueBundle), this is: TBoundValueMap<FBoneTransformAnimationAttribute>*
	// For the UAF pose format (FLODPose), this is: nullptr (@see GetOutAtomRotations)
	uint8* GetPoseBufferData() const
	{
		return PoseBufferData;
	}

	// Returns the number of bone transforms within the pose buffer
	uint32 GetNumBones() const
	{
		return NumBones;
	}

	// Returns the pose format
	EAnimationPoseFormatType GetPoseFormat() const
	{
		return PoseFormat;
	}

protected:
	static TArrayView<FQuat>& GetDummyQuatView()
	{
		static TArrayView<FQuat> DummyView;
		return DummyView;
	}

	static TArrayView<FVector>& GetDummyVectorView()
	{
		static TArrayView<FVector> DummyView;
		return DummyView;
	}

	const BoneTrackArray& RotationPairs;
	const BoneTrackArray& TranslationPairs;
	const BoneTrackArray& ScalePairs;

	// UAF FLODPose format
	TArrayView<FQuat>& OutAtomRotations;
	TArrayView<FVector>& OutAtomTranslations;
	TArrayView<FVector>& OutAtomScales3D;

	uint8* PoseBufferData;
	uint32 NumBones;

	EAnimationPoseFormatType PoseFormat;
};

} // end namespace UE::Anim

/*
* Helper macro to iterate two NON OVERLAPPING arrays/array views using restricted raw pointers
* - ItFirstType and ItFirstMember refer to the first array type and variable. It will be accessed through It pointer (all pointers are incremented automatically)
* - ItSecondType and ItSecondMember refer to the second array type variable. It can be accessed through ItRet pointer (all pointers are incremented automatically)
* - ItNumElements is the number of elements that we want to process and that have to exist on BOTH arrays
* Inside the Loop, we can use two pointers :
* - ItFirst : Pointer to the element currently iterated on the first array
* - ItSecond : Pointer to the element currently iterated on the second array 
* 
* Example of iteration over a FQuat array and writing values in a FTransform array
*         ITERATE_ATOMS_START(FQuat, DecompressionData.OutAtomRotations, FTransform, OutAtoms, NumTransforms)
*             ItSecond->SetRotation(*ItFirst);
*         ITERATE_ATOMS_END()
*/
#define ITERATE_NON_OVERLAPPING_ARRAYS_START(ItFirstType, ItFirstMember, ItSecondType, ItSecondMember, ItNumElements) \
if (ItNumElements > 0) \
{ \
	check(ItFirstMember.Num() >= ItNumElements && ItSecondMember.Num() >= ItNumElements); \
	const ItFirstType* RESTRICT ItFirst = ItFirstMember.GetData(); \
	const ItFirstType* RESTRICT ItFirstEnd = ItFirst + ItNumElements; \
	ItSecondType* RESTRICT ItSecond = ItSecondMember.GetData(); \
	for (; ItFirst != ItFirstEnd; ++ItFirst, ++ItSecond) \
	{

#define ITERATE_NON_OVERLAPPING_ARRAYS_END() }}
