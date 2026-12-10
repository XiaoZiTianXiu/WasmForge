// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RetargetingTools.h"
#include "AnimationRuntime.h"
#include "Animation/SkeletonRemappingRegistry.h"
#include "Animation/SkeletonRemapping.h"

namespace UE::UAF
{
	void FRetargetingTools::BuildRetargetingPairs(
	    const UE::UAF::FLODPose& SourcePose,
	    const UE::UAF::FLODPose& TargetPose,
	    const FRemapPoseData& RemapPoseData,
	    const USkeleton* SourceSkeleton,
	    const USkeleton* TargetSkeleton,
	    bool bUseSourceRetargetModes,
	    bool bDisableRetargeting,
		BoneTrackArray& OutSkeletonPairs,
	    BoneTrackArray& OutAnimScalePairs,
	    BoneTrackArray& OutAnimRelativePairs,
	    BoneTrackArray& OutOrientAndScalePairs)
	{
		OutSkeletonPairs.Reset();
	    OutAnimScalePairs.Reset();
	    OutAnimRelativePairs.Reset();
	    OutOrientAndScalePairs.Reset();

		const int32 SourceLODLevel = SourcePose.LODLevel;
		const int32 TargetLODLevel = TargetPose.LODLevel;

	    const TArrayView<const FBoneIndexType> SourcePoseToSkeletonBoneIndexMap = SourcePose.GetLODBoneIndexToSkeletonBoneIndexMap();
	    const TArrayView<const FBoneIndexType> TargetPoseToSkeletonBoneIndexMap = TargetPose.GetLODBoneIndexToSkeletonBoneIndexMap();
		const TArray<FRemappedBone>& SourceToTargetPoseBoneIndexMap = RemapPoseData.SourceToTargetBoneIndexMapPerLOD[SourceLODLevel][TargetLODLevel].BoneIndexMap; // Source LODPose -> target LODPose

		// Iterate through all bones available in the source as well as the target skeleton/pose.
	    for (const FRemappedBone& RemappedBone : SourceToTargetPoseBoneIndexMap)
	    {
	        const int32 SourcePoseBoneIndex = RemappedBone.SourceBoneIndex;
	        const int32 TargetPoseBoneIndex = RemappedBone.TargetBoneIndex;
	        if (!SourcePoseToSkeletonBoneIndexMap.IsValidIndex(SourcePoseBoneIndex) || !TargetPoseToSkeletonBoneIndexMap.IsValidIndex(TargetPoseBoneIndex))
	        {
	            continue;
	        }

	        // The maps hold FBoneIndexType values, so a bone that a skeleton does not have reads as INVALID_BONE_INDEX, not INDEX_NONE.
	        // A pair holds a source skeleton bone index, so skip a bone that the source skeleton does not have.
	        const FBoneIndexType SourcePoseSkeletonBoneIndex = SourcePoseToSkeletonBoneIndexMap[SourcePoseBoneIndex];
	        if (SourcePoseSkeletonBoneIndex == INVALID_BONE_INDEX)
	        {
		        continue;
	        }

	        // A pair does not need the target skeleton bone, so keep a bone that the target skeleton does not have.
	        // The source skeleton can still give the bone a retarget mode.
	        const FBoneIndexType TargetPoseSkeletonBoneIndex = TargetPoseToSkeletonBoneIndexMap[TargetPoseBoneIndex];
	        const int32 SourceSkeletonBoneIndex = SourcePoseSkeletonBoneIndex;
	        const int32 TargetSkeletonBoneIndex = (TargetPoseSkeletonBoneIndex != INVALID_BONE_INDEX) ? TargetPoseSkeletonBoneIndex : INDEX_NONE;

	    	const EBoneTranslationRetargetingMode::Type Mode = FAnimationRuntime::GetBoneTranslationRetargetingMode(
				bUseSourceRetargetModes,
				SourceSkeletonBoneIndex,
				TargetSkeletonBoneIndex,
				SourceSkeleton,
				TargetSkeleton,
				bDisableRetargeting);

	        switch (Mode)
	        {
				case EBoneTranslationRetargetingMode::Skeleton:
				{
					// (AtomIndex = Target LODPose, TrackIndex = Source Skeleton)
					OutSkeletonPairs.Add(BoneTrackPair(TargetPoseBoneIndex, SourceSkeletonBoneIndex));
					break;
				}

				case EBoneTranslationRetargetingMode::AnimationScaled:
	        	{
					// (AtomIndex = Target LODPose, TrackIndex = Source Skeleton)
	        		OutAnimScalePairs.Add(BoneTrackPair(TargetPoseBoneIndex, SourceSkeletonBoneIndex));
	        		break;
	        	}

				case EBoneTranslationRetargetingMode::AnimationRelative:
	        	{
	        		if (!SourcePose.IsAdditive())
	        		{
	        			OutAnimRelativePairs.Add(BoneTrackPair(TargetPoseBoneIndex, SourceSkeletonBoneIndex));
	        		}
	        		break;
				}

	            case EBoneTranslationRetargetingMode::OrientAndScale:
		        {
			        if (!SourcePose.IsAdditive())
			        {
				        OutOrientAndScalePairs.Add(BoneTrackPair(TargetPoseBoneIndex, SourceSkeletonBoneIndex));
			        }
	        		break;
		        }

	            default:
		        {
			        break;
		        }
	        }
	    }
	}

	void FRetargetingTools::ReferencePoseRetarget(
		const USkeleton* SourceSkeleton,
		const USkeleton* TargetSkeleton,
		const FSkeletonRemapping& SkeletonRemapping,
		bool bUseSourceRetargetModes,
		bool bDisableRetargeting,
		EAdditiveAnimationType AdditiveType,
		UE::UAF::FLODPose& OutPose)
	{
		if (!SkeletonRemapping.RequiresReferencePoseRetarget())
		{
			return;
		}

		const TArrayView<const FBoneIndexType> PoseToSkeletonBoneIndexMap = OutPose.GetLODBoneIndexToSkeletonBoneIndexMap();
		const int32 NumLODBones = PoseToSkeletonBoneIndexMap.Num();

		if (NumLODBones == 0)
		{
			return;
		}

		// Note that the root bone does not require fix-up because it has no parent bone
		const bool bIsFirstRootTransform = PoseToSkeletonBoneIndexMap[0] == 0;

		if (AdditiveType != AAT_None)
		{
			// Additive
			for (int32 LODBoneIndex = bIsFirstRootTransform ? 1 : 0; LODBoneIndex < NumLODBones; ++LODBoneIndex)
			{
				const int32 TargetSkeletonBoneIndex = PoseToSkeletonBoneIndexMap[LODBoneIndex];
				// The map holds FBoneIndexType values, so a bone that the skeleton does not have reads as INVALID_BONE_INDEX, not INDEX_NONE.
				if (TargetSkeletonBoneIndex == INVALID_BONE_INDEX)
				{
					continue;
				}

				// Mesh space additives do not require a rotation fix-up
				if (AdditiveType == AAT_LocalSpaceBase)
				{
					OutPose.LocalTransformsView[LODBoneIndex].SetRotation(
						SkeletonRemapping.RetargetAdditiveRotationToTargetSkeleton(
							TargetSkeletonBoneIndex,
							OutPose.LocalTransformsView[LODBoneIndex].GetRotation()));
				}

				constexpr bool bIsAdditive = true;
				TranslationRetargetReferencePoseBone<bIsAdditive>(
					SourceSkeleton,
					TargetSkeleton,
					SkeletonRemapping,
					bUseSourceRetargetModes,
					bDisableRetargeting,
					LODBoneIndex,
					TargetSkeletonBoneIndex,
					OutPose);
			}
		}
		else
		{
			// Non-additive
			for (int32 LODBoneIndex = bIsFirstRootTransform ? 1 : 0; LODBoneIndex < NumLODBones; ++LODBoneIndex)
			{
				const int32 TargetSkeletonBoneIndex = PoseToSkeletonBoneIndexMap[LODBoneIndex];
				// The map holds FBoneIndexType values, so a bone that the skeleton does not have reads as INVALID_BONE_INDEX, not INDEX_NONE.
				if (TargetSkeletonBoneIndex == INVALID_BONE_INDEX)
				{
					continue;
				}

				OutPose.LocalTransformsView[LODBoneIndex].SetRotation(
					SkeletonRemapping.RetargetBoneRotationToTargetSkeleton(
						TargetSkeletonBoneIndex,
						OutPose.LocalTransformsView[LODBoneIndex].GetRotation()));

				constexpr bool bIsAdditive = false;
				TranslationRetargetReferencePoseBone<bIsAdditive>(
					SourceSkeleton,
					TargetSkeleton,
					SkeletonRemapping,
					bUseSourceRetargetModes,
					bDisableRetargeting,
					LODBoneIndex,
					TargetSkeletonBoneIndex,
					OutPose);
			}
		}
	}

	using FReferencePoseRetargetTransformsFun = void(*)(
		const USkeleton* SourceSkeleton,
		const USkeleton* TargetSkeleton,
		const FSkeletonRemapping& SkeletonRemapping,
		bool bUseSourceRetargetModes,
		bool bDisableRetargeting,
		EAdditiveAnimationType AdditiveType,
		TBoundValueMap<FBoneTransformAnimationAttribute>& OutBoneTransforms);

	template<class TransformType>
	static void ReferencePoseRetargetTransforms(
		const USkeleton* SourceSkeleton,
		const USkeleton* TargetSkeleton,
		const FSkeletonRemapping& SkeletonRemapping,
		bool bUseSourceRetargetModes,
		bool bDisableRetargeting,
		EAdditiveAnimationType AdditiveType,
		TBoundValueMap<FBoneTransformAnimationAttribute>& OutBoneTransforms)
	{
		TransformType* BoneTransforms = OutBoneTransforms.GetData<TransformType>();

		const FTypedSetSchema& BoneSet = OutBoneTransforms.GetTypedSet();
		const int32 NumBoneTransforms = OutBoneTransforms.Num();

		// Note that the root bone does not require fix-up because it has no parent bone
		const bool bIsFirstRootTransform = BoneSet.GetBindingIndex(FAttributeSetIndex(0)).IsRootBone();

		if (AdditiveType != AAT_None)
		{
			// Additive
			for (FAttributeSetIndex BoneSetIndex(bIsFirstRootTransform ? 1 : 0); BoneSetIndex < NumBoneTransforms; ++BoneSetIndex)
			{
				const int32 TargetSkeletonBoneIndex = BoneSet.GetBindingIndex(BoneSetIndex).GetInt();
				if (TargetSkeletonBoneIndex == INDEX_NONE)
				{
					continue;
				}

				TransformType& BoneTransform = BoneTransforms[BoneSetIndex.GetInt()];

				// Mesh space additives do not require fix-up
				if (AdditiveType == AAT_LocalSpaceBase)
				{
					const FQuat OldRotation(BoneTransform.GetRotation());
					const FQuat NewRotation = SkeletonRemapping.RetargetAdditiveRotationToTargetSkeleton(TargetSkeletonBoneIndex, OldRotation);

					BoneTransform.SetRotation(typename TransformType::QuatType(NewRotation));
				}

				// Check what retarget mode to use for the translational retargeting for this specific bone.
				const int32 SourceSkeletonBoneIndex = SkeletonRemapping.GetSourceSkeletonBoneIndex(TargetSkeletonBoneIndex);
				const EBoneTranslationRetargetingMode::Type RetargetMode = FAnimationRuntime::GetBoneTranslationRetargetingMode(
					bUseSourceRetargetModes,
					SourceSkeletonBoneIndex,
					TargetSkeletonBoneIndex,
					SourceSkeleton,
					TargetSkeleton,
					bDisableRetargeting);

				if (RetargetMode != EBoneTranslationRetargetingMode::Skeleton)
				{
					const FVector OldTranslation(BoneTransform.GetTranslation());
					const FVector NewTranslation = SkeletonRemapping.RetargetAdditiveTranslationToTargetSkeleton(TargetSkeletonBoneIndex, OldTranslation);

					BoneTransform.SetTranslation(typename TransformType::Vector3Type(NewTranslation));
				}
			}
		}
		else
		{
			// Non-additive
			for (FAttributeSetIndex BoneSetIndex(bIsFirstRootTransform ? 1 : 0); BoneSetIndex < NumBoneTransforms; ++BoneSetIndex)
			{
				const int32 TargetSkeletonBoneIndex = BoneSet.GetBindingIndex(BoneSetIndex).GetInt();
				if (TargetSkeletonBoneIndex == INDEX_NONE)
				{
					continue;
				}

				TransformType& BoneTransform = BoneTransforms[BoneSetIndex.GetInt()];

				{
					const FQuat OldRotation(BoneTransform.GetRotation());
					const FQuat NewRotation = SkeletonRemapping.RetargetBoneRotationToTargetSkeleton(TargetSkeletonBoneIndex, OldRotation);

					BoneTransform.SetRotation(typename TransformType::QuatType(NewRotation));
				}

				// Check what retarget mode to use for the translational retargeting for this specific bone.
				const int32 SourceSkeletonBoneIndex = SkeletonRemapping.GetSourceSkeletonBoneIndex(TargetSkeletonBoneIndex);
				const EBoneTranslationRetargetingMode::Type RetargetMode = FAnimationRuntime::GetBoneTranslationRetargetingMode(
					bUseSourceRetargetModes,
					SourceSkeletonBoneIndex,
					TargetSkeletonBoneIndex,
					SourceSkeleton,
					TargetSkeleton,
					bDisableRetargeting);

				if (RetargetMode != EBoneTranslationRetargetingMode::Skeleton)
				{
					const FVector OldTranslation(BoneTransform.GetTranslation());
					const FVector NewTranslation = SkeletonRemapping.RetargetBoneTranslationToTargetSkeleton(TargetSkeletonBoneIndex, OldTranslation);

					BoneTransform.SetTranslation(typename TransformType::Vector3Type(NewTranslation));
				}
			}
		}
	}

	// Indexed by EBoneTransformType
	static const FReferencePoseRetargetTransformsFun ReferencePoseRetargetTransformsFunMap[NUM_BONE_TRANSFORM_TYPES] =
	{
		&ReferencePoseRetargetTransforms<FVQSTransformf>,
		&ReferencePoseRetargetTransforms<FVQSTransformd>,
		&ReferencePoseRetargetTransforms<FVQVTransformf>,
		&ReferencePoseRetargetTransforms<FVQVTransformd>,
	};

	void FRetargetingTools::ReferencePoseRetarget(
		const USkeleton* SourceSkeleton,
		const USkeleton* TargetSkeleton,
		const FSkeletonRemapping& SkeletonRemapping,
		bool bUseSourceRetargetModes,
		bool bDisableRetargeting,
		EAdditiveAnimationType AdditiveType,
		TBoundValueMap<FBoneTransformAnimationAttribute>& OutBoneTransforms)
	{
		if (!SkeletonRemapping.RequiresReferencePoseRetarget())
		{
			return;
		}

		if (OutBoneTransforms.IsEmpty())
		{
			return;
		}

		checkf((uint32)OutBoneTransforms.GetTransformType() < NUM_BONE_TRANSFORM_TYPES, TEXT("Unexpected format value."));

		const FReferencePoseRetargetTransformsFun ImplFun = ReferencePoseRetargetTransformsFunMap[(uint8)OutBoneTransforms.GetTransformType()];
		(*ImplFun)(SourceSkeleton, TargetSkeleton, SkeletonRemapping, bUseSourceRetargetModes, bDisableRetargeting, AdditiveType, OutBoneTransforms);
	}
	
	void FRetargetingTools::RetargetBoneTransform(
			const FReferencePose& ReferencePose,
			const USkeleton* SourceSkeleton,
			const USkeleton* TargetSkeleton,
			const FName& SourceName,
			const TArray<FTransform>& RetargetTransforms,
			FTransform& BoneTransform,
			const int32 SkeletonBoneIndex,
			const int32 LODBoneIndex,
			const bool bIsBakedAdditive,
			const bool bDisableRetargeting)
	{
		check(!RetargetTransforms.IsEmpty());
		if (!SourceSkeleton)
		{
			return;
		}

		const FSkeletonRemapping& SkeletonRemapping = UE::Anim::FSkeletonRemappingRegistry::Get().GetRemapping(SourceSkeleton, TargetSkeleton);
		const int32 TargetSkeletonBoneIndex = ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(LODBoneIndex);
		const int32 SourceSkeletonBoneIndex = SkeletonRemapping.IsValid() ? SkeletonRemapping.GetSourceSkeletonBoneIndex(TargetSkeletonBoneIndex) : SkeletonBoneIndex;

		const bool UseSourceRetargetModes = TargetSkeleton->GetUseRetargetModesFromCompatibleSkeleton();
		const EBoneTranslationRetargetingMode::Type RetargetMode = UseSourceRetargetModes 
			? SourceSkeleton->GetBoneTranslationRetargetingMode(SourceSkeletonBoneIndex, bDisableRetargeting) 
			: TargetSkeleton->GetBoneTranslationRetargetingMode(TargetSkeletonBoneIndex, bDisableRetargeting);

		switch (RetargetMode)
		{
		case EBoneTranslationRetargetingMode::AnimationScaled:
			{
				// @todo - precache that in FBoneContainer when we have SkeletonIndex->TrackIndex mapping. So we can just apply scale right away.
				if (RetargetTransforms.IsValidIndex(SourceSkeletonBoneIndex))
				{
					const TArray<FTransform>& SkeletonRefPoseArray = RetargetTransforms;
					const float SourceTranslationLength = SkeletonRefPoseArray[SourceSkeletonBoneIndex].GetTranslation().Size();
					if (SourceTranslationLength > UE_KINDA_SMALL_NUMBER)
					{
						const float TargetTranslationLength = ReferencePose.GetRefPoseTranslation(LODBoneIndex).Size();
						BoneTransform.ScaleTranslation(TargetTranslationLength / SourceTranslationLength);
					}
				}
				break;
			}

		case EBoneTranslationRetargetingMode::Skeleton:
			{
				BoneTransform.SetTranslation(bIsBakedAdditive ? FVector::ZeroVector : ReferencePose.GetRefPoseTranslation(LODBoneIndex));
				break;
			}

		case EBoneTranslationRetargetingMode::AnimationRelative:
			{
				// With baked additive animations, Animation Relative delta gets canceled out, so we can skip it.
				// (A1 + Rel) - (A2 + Rel) = A1 - A2.
				if (!bIsBakedAdditive)
				{
					const TArray<FTransform>& AuthoredOnRefSkeleton = RetargetTransforms;

					// Remap the base pose onto the target skeleton so that we are working entirely in target space
					if (AuthoredOnRefSkeleton.IsValidIndex(SourceSkeletonBoneIndex))
					{
						FTransform BaseTransform = AuthoredOnRefSkeleton[SourceSkeletonBoneIndex];
						RetargetBone_AnimRelative(LODBoneIndex,
							TargetSkeletonBoneIndex,
							ReferencePose,
							SkeletonRemapping,
							BaseTransform,
							BoneTransform);
					}
				}
				break;
			}

		case EBoneTranslationRetargetingMode::OrientAndScale:
			{
				if (!bIsBakedAdditive)
				{
					const TArray<FTransform>& AuthoredOnRefSkeleton = RetargetTransforms;
					if (AuthoredOnRefSkeleton.IsValidIndex(SourceSkeletonBoneIndex))
					{
						const FVector SourceSkelTrans = AuthoredOnRefSkeleton[SourceSkeletonBoneIndex].GetTranslation();
						const FVector TargetSkelTrans = ReferencePose.GetRefPoseTranslation(LODBoneIndex);

						// If translations are identical, we don't need to do any retargeting
						if (!SourceSkelTrans.Equals(TargetSkelTrans, BONE_TRANS_RT_ORIENT_AND_SCALE_PRECISION))
						{
							const float SourceSkelTransLength = SourceSkelTrans.Size();
							const float TargetSkelTransLength = TargetSkelTrans.Size();

							// this only works on non zero vectors.
							if (!FMath::IsNearlyZero(SourceSkelTransLength * TargetSkelTransLength))
							{
								const FVector SourceSkelTransDir = SourceSkelTrans / SourceSkelTransLength;
								const FVector TargetSkelTransDir = TargetSkelTrans / TargetSkelTransLength;

								const FQuat DeltaRotation = FQuat::FindBetweenNormals(SourceSkelTransDir, TargetSkelTransDir);
								const float Scale = TargetSkelTransLength / SourceSkelTransLength;

								const FVector AnimatedTranslation = BoneTransform.GetTranslation();
								// If Translation is not animated, we can just copy the TargetTranslation. No retargeting needs to be done.
								const FVector NewTranslation = (AnimatedTranslation - SourceSkelTrans).IsNearlyZero(BONE_TRANS_RT_ORIENT_AND_SCALE_PRECISION) ?
									TargetSkelTrans :
									DeltaRotation.RotateVector(AnimatedTranslation) * Scale;

								BoneTransform.SetTranslation(NewTranslation);
							}
						}
					}
				}
				break;
			}
		}
	}

	void FRetargetingTools::RetargetBone_AnimRelative(
		const int32 TargetPoseBoneIndex,
		const int32 TargetSkeletonBoneIndex,
		const FReferencePose& TargetReferencePose,
		const FSkeletonRemapping& SourceToTargetRemapping,
		FTransform BaseTransform,
		FTransform& InOutBoneTransform)
	{
		const FTransform& RefPoseTransform = TargetReferencePose.GetRefPoseTransform(TargetPoseBoneIndex);

		// Remap the base pose onto the target skeleton so that we are working entirely in target space
		if (SourceToTargetRemapping.RequiresReferencePoseRetarget())
		{
			if (TargetSkeletonBoneIndex != INDEX_NONE)
			{
				BaseTransform = SourceToTargetRemapping.RetargetBoneTransformToTargetSkeleton(TargetSkeletonBoneIndex, BaseTransform);
			}
		}

		// Apply the retargeting as if it were an additive difference between the current skeleton and the retarget skeleton. 
		InOutBoneTransform.SetRotation(InOutBoneTransform.GetRotation() * BaseTransform.GetRotation().Inverse() * RefPoseTransform.GetRotation());
		InOutBoneTransform.SetTranslation(InOutBoneTransform.GetTranslation() + (RefPoseTransform.GetTranslation() - BaseTransform.GetTranslation()));
		InOutBoneTransform.SetScale3D(InOutBoneTransform.GetScale3D() * (RefPoseTransform.GetScale3D() * BaseTransform.GetSafeScaleReciprocal(BaseTransform.GetScale3D())));
		InOutBoneTransform.NormalizeRotation();
	}

	void FRetargetingTools::RetargetPose(
		const FReferencePose& TargetReferencePose,
		const FSkeletonRemapping& SourceToTargetRemapping,
		BoneTrackArray& SkeletonRetargetingPairs,
		BoneTrackArray& AnimScaleRetargetingPairs,
		BoneTrackArray& AnimRelativeRetargetingPairs,
		BoneTrackArray& OrientAndScaleRetargetingPairs,
		const TArray<FTransform>& SourceReferencePoseTransforms,
		FLODPose& OutPose,
		const bool bIsBakedAdditive)
	{
		// Anim Scale Retargeting
		int32 const NumBonesToScaleRetarget = AnimScaleRetargetingPairs.Num();
		if (NumBonesToScaleRetarget > 0)
		{
			TArray<FTransform> const& AuthoredOnRefSkeleton = SourceReferencePoseTransforms;

			for (const BoneTrackPair& BonePair : AnimScaleRetargetingPairs)
			{
				const int32 LODBoneIndex(BonePair.AtomIndex);
				const int32 SourceSkeletonBoneIndex = BonePair.TrackIndex;
				if (!AuthoredOnRefSkeleton.IsValidIndex(SourceSkeletonBoneIndex))
				{
					continue;
				}

				// @todo - precache that in FBoneContainer when we have SkeletonIndex->TrackIndex mapping. So we can just apply scale right away.
				float const SourceTranslationLength = AuthoredOnRefSkeleton[SourceSkeletonBoneIndex].GetTranslation().Size();
				if (SourceTranslationLength > UE_KINDA_SMALL_NUMBER)
				{
					float const TargetTranslationLength = TargetReferencePose.GetRefPoseTranslation(LODBoneIndex).Size();
					OutPose.LocalTransformsView[LODBoneIndex].ScaleTranslation(TargetTranslationLength / SourceTranslationLength);
				}
			}
		}

		// Anim Relative Retargeting
		int32 const NumBonesToRelativeRetarget = AnimRelativeRetargetingPairs.Num();
		if (NumBonesToRelativeRetarget > 0)
		{
			TArray<FTransform> const& AuthoredOnRefSkeleton = SourceReferencePoseTransforms;

			for (const BoneTrackPair& BonePair : AnimRelativeRetargetingPairs)
			{
				const int32 LODBoneIndex(BonePair.AtomIndex);
				const int32 SourceSkeletonBoneIndex = BonePair.TrackIndex;
				if (!AuthoredOnRefSkeleton.IsValidIndex(SourceSkeletonBoneIndex))
				{
					continue;
				}

				const FTransform& BaseTransform = AuthoredOnRefSkeleton[SourceSkeletonBoneIndex];
				FTransform RetargetTransform = OutPose.LocalTransformsView[LODBoneIndex];
				const int32 TargetSkeletonBoneIndex = SourceToTargetRemapping.GetTargetSkeletonBoneIndex(SourceSkeletonBoneIndex);

				RetargetBone_AnimRelative(LODBoneIndex,
					TargetSkeletonBoneIndex,
					TargetReferencePose,
					SourceToTargetRemapping,
					BaseTransform,
					RetargetTransform);

				OutPose.LocalTransformsView[LODBoneIndex] = RetargetTransform;
			}
		}

		if (!SkeletonRetargetingPairs.IsEmpty())
		{
			for (const BoneTrackPair& BonePair : SkeletonRetargetingPairs)
			{
				const int32 LODBoneIndex(BonePair.AtomIndex);
				const int32 SourceSkeletonBoneIndex = BonePair.TrackIndex;
				// For baked additives the Skeleton-mode translation delta should be zero (matches FRetargetingTools::RetargetBoneTransform
				// and the attribute-based DecompressPose path) using the ref pose translation would inject the rest-pose offset as a delta.
				OutPose.LocalTransformsView[LODBoneIndex].SetTranslation(bIsBakedAdditive ? FVector::ZeroVector : OutPose.GetRefPose().GetRefPoseTransform(LODBoneIndex).GetTranslation());
			}
		}

		// TODO : Have to recreate GetRetargetSourceCachedData for optimization
		const int32 NumBonesToOrientAndScaleRetarget = OrientAndScaleRetargetingPairs.Num();
		if (NumBonesToOrientAndScaleRetarget > 0)
		{
			const TArray<FTransform>& AuthoredOnRefSkeleton = SourceReferencePoseTransforms;

			for (const BoneTrackPair& BonePair : OrientAndScaleRetargetingPairs)
			{
				const int32 LODBoneIndex(BonePair.AtomIndex);
				const int32 SourceSkeletonBoneIndex = BonePair.TrackIndex;

				const bool bValidTargetPoseIndex = LODBoneIndex >= 0 && LODBoneIndex < OutPose.GetNumBones();
				if (AuthoredOnRefSkeleton.IsValidIndex(SourceSkeletonBoneIndex) && bValidTargetPoseIndex)
				{
					const FVector SourceSkelTrans = AuthoredOnRefSkeleton[SourceSkeletonBoneIndex].GetTranslation();

					// Use the incoming reference pose (populated with either a SkeletalMesh or Skeleton ref-skeleton).
					const FVector TargetSkelTrans = TargetReferencePose.GetRefPoseTranslation(LODBoneIndex);
			
					// If translations are identical, we don't need to do any retargeting
					if (!SourceSkelTrans.Equals(TargetSkelTrans, BONE_TRANS_RT_ORIENT_AND_SCALE_PRECISION))
					{
						const float SourceSkelTransLength = SourceSkelTrans.Size();
						const float TargetSkelTransLength = TargetSkelTrans.Size();

						// this only works on non zero vectors.
						if (!FMath::IsNearlyZero(SourceSkelTransLength * TargetSkelTransLength))
						{
							const FVector SourceSkelTransDir = SourceSkelTrans / SourceSkelTransLength;
							const FVector TargetSkelTransDir = TargetSkelTrans / TargetSkelTransLength;

							const FQuat DeltaRotation = FQuat::FindBetweenNormals(SourceSkelTransDir, TargetSkelTransDir);
							const float Scale = TargetSkelTransLength / SourceSkelTransLength;

							const FVector AnimatedTranslation = OutPose.LocalTransformsView[LODBoneIndex].GetTranslation();
							// If Translation is not animated, we can just copy the TargetTranslation. No retargeting needs to be done.
							const FVector NewTranslation = (AnimatedTranslation - SourceSkelTrans).IsNearlyZero(BONE_TRANS_RT_ORIENT_AND_SCALE_PRECISION) ?
								TargetSkelTrans :
								DeltaRotation.RotateVector(AnimatedTranslation) * Scale;

							OutPose.LocalTransformsView[LODBoneIndex].SetTranslation(NewTranslation);
						}
					}
				}
			}
		}
	}

	using FRetargetPoseTransformsFun = void(*)(
		const TBoundValueMap<FBoneTransformAnimationAttribute>& TargetReferenceBoneTransforms,
		const FSkeletonRemapping& SourceToTargetRemapping,
		const BoneTrackArray& SkeletonRetargetingPairs,
		const BoneTrackArray& AnimScaleRetargetingPairs,
		const BoneTrackArray& AnimRelativeRetargetingPairs,
		const BoneTrackArray& OrientAndScaleRetargetingPairs,
		const TArray<FTransform>& SourceReferencePoseTransforms,
		const bool bIsBakedAdditive,
		TBoundValueMap<FBoneTransformAnimationAttribute>& OutBoneTransforms);

	template<class TransformType>
	static void RetargetPoseTransforms(
		const TBoundValueMap<FBoneTransformAnimationAttribute>& TargetReferenceBoneTransforms,
		const FSkeletonRemapping& SourceToTargetRemapping,
		const BoneTrackArray& SkeletonRetargetingPairs,
		const BoneTrackArray& AnimScaleRetargetingPairs,
		const BoneTrackArray& AnimRelativeRetargetingPairs,
		const BoneTrackArray& OrientAndScaleRetargetingPairs,
		const TArray<FTransform>& SourceReferencePoseTransforms,
		const bool bIsBakedAdditive,
		TBoundValueMap<FBoneTransformAnimationAttribute>& OutBoneTransforms)
	{
		// Reference transforms should have the most degrees of freedom and the highest precision.
		const FVQVTransformd* TargetReferenceBoneTransformsRaw = TargetReferenceBoneTransforms.GetData<FVQVTransformd>();
		TransformType* BoneTransformsRaw = OutBoneTransforms.GetData<TransformType>();

		const FTypedSetSchema& TargetReferenceBoneSet = TargetReferenceBoneTransforms.GetTypedSet();
		const FTypedSetSchema& BoneSet = OutBoneTransforms.GetTypedSet();

		// Anim Scale Retargeting
		int32 const NumBonesToScaleRetarget = AnimScaleRetargetingPairs.Num();
		if (NumBonesToScaleRetarget > 0)
		{
			const TArray<FTransform>& AuthoredOnRefSkeleton = SourceReferencePoseTransforms;

			for (const BoneTrackPair& BonePair : AnimScaleRetargetingPairs)
			{
				const int32 SourceSkeletonBoneIndex = BonePair.TrackIndex;
				if (!AuthoredOnRefSkeleton.IsValidIndex(SourceSkeletonBoneIndex))
				{
					continue;
				}

				// @todo - precache that in FBoneContainer when we have SkeletonIndex->TrackIndex mapping. So we can just apply scale right away.
				const double SourceTranslationLengthSq = AuthoredOnRefSkeleton[SourceSkeletonBoneIndex].GetTranslation().SizeSquared();
				if (SourceTranslationLengthSq > (UE_KINDA_SMALL_NUMBER * UE_KINDA_SMALL_NUMBER))
				{
					const FAttributeSetIndex BoneSetIndex(BonePair.AtomIndex);
					const FAttributeBindingIndex BoneBindingIndex = BoneSet.GetBindingIndex(BoneSetIndex);
					const FAttributeSetIndex TargetReferenceBoneSetIndex = TargetReferenceBoneSet.GetIndex(BoneBindingIndex);
					checkf(TargetReferenceBoneSet.IsValidIndex(TargetReferenceBoneSetIndex), TEXT("Invalid reference bone set index."));

					const double TargetTranslationLength = TargetReferenceBoneTransformsRaw[TargetReferenceBoneSetIndex.GetInt()].GetTranslation().Size();

					BoneTransformsRaw[BoneSetIndex.GetInt()].ScaleTranslation(TargetTranslationLength / FMath::Sqrt(SourceTranslationLengthSq));
				}
			}
		}

		// Anim Relative Retargeting
		int32 const NumBonesToRelativeRetarget = AnimRelativeRetargetingPairs.Num();
		if (NumBonesToRelativeRetarget > 0)
		{
			const TArray<FTransform>& AuthoredOnRefSkeleton = SourceReferencePoseTransforms;

			for (const BoneTrackPair& BonePair : AnimRelativeRetargetingPairs)
			{
				const int32 SourceSkeletonBoneIndex = BonePair.TrackIndex;
				if (!AuthoredOnRefSkeleton.IsValidIndex(SourceSkeletonBoneIndex))
				{
					continue;
				}

				// Remap the base pose onto the target skeleton so that we are working entirely in target space
				FTransform BaseTransform = AuthoredOnRefSkeleton[SourceSkeletonBoneIndex];
				if (SourceToTargetRemapping.RequiresReferencePoseRetarget())
				{
					const int32 TargetSkeletonBoneIndex = SourceToTargetRemapping.GetTargetSkeletonBoneIndex(SourceSkeletonBoneIndex);
					BaseTransform = SourceToTargetRemapping.RetargetBoneTransformToTargetSkeleton(TargetSkeletonBoneIndex, BaseTransform);
				}
				const TransformType BaseTransformTyped(BaseTransform);

				const FAttributeSetIndex BoneSetIndex(BonePair.AtomIndex);
				const FAttributeBindingIndex BoneBindingIndex = BoneSet.GetBindingIndex(BoneSetIndex);
				const FAttributeSetIndex TargetReferenceBoneSetIndex = TargetReferenceBoneSet.GetIndex(BoneBindingIndex);
				checkf(TargetReferenceBoneSet.IsValidIndex(TargetReferenceBoneSetIndex), TEXT("Invalid reference bone set index."));

				const TransformType RefPoseTransform = TransformType(TargetReferenceBoneTransformsRaw[TargetReferenceBoneSetIndex.GetInt()]);

				TransformType& BoneTransform = BoneTransformsRaw[BoneSetIndex.GetInt()];

				// Apply the retargeting as if it were an additive difference between the current skeleton and the retarget skeleton.
				BoneTransform.SetRotation(BoneTransform.GetRotation() * BaseTransformTyped.GetRotation().Inverse() * RefPoseTransform.GetRotation());
				BoneTransform.SetTranslation(BoneTransform.GetTranslation() + (RefPoseTransform.GetTranslation() - BaseTransformTyped.GetTranslation()));
				BoneTransform.SetScale(BoneTransform.GetScale() * (RefPoseTransform.GetScale() * BaseTransformTyped.GetSafeScaleReciprocal(BaseTransformTyped.GetScale())));
				BoneTransform.NormalizeRotation();
			}
		}

		if (!SkeletonRetargetingPairs.IsEmpty())
		{
			for (const BoneTrackPair& BonePair : SkeletonRetargetingPairs)
			{
				const FAttributeSetIndex BoneSetIndex(BonePair.AtomIndex);
				const FAttributeBindingIndex BoneBindingIndex = BoneSet.GetBindingIndex(BoneSetIndex);
				const FAttributeSetIndex TargetReferenceBoneSetIndex = TargetReferenceBoneSet.GetIndex(BoneBindingIndex);
				checkf(TargetReferenceBoneSet.IsValidIndex(TargetReferenceBoneSetIndex), TEXT("Invalid reference bone set index."));

				// For baked additives the Skeleton-mode translation delta should be zero (matches FRetargetingTools::RetargetBoneTransform
				// and the attribute-based DecompressPose path) using the ref pose translation would inject the rest-pose offset as a delta.

				BoneTransformsRaw[BoneSetIndex.GetInt()].SetTranslation(
					bIsBakedAdditive ?
					TransformType::Vector3Type::ZeroVector :
					typename TransformType::Vector3Type(TargetReferenceBoneTransformsRaw[TargetReferenceBoneSetIndex.GetInt()].GetTranslation()));
			}
		}

		// TODO : Have to recreate GetRetargetSourceCachedData for optimization
		const int32 NumBonesToOrientAndScaleRetarget = OrientAndScaleRetargetingPairs.Num();
		if (NumBonesToOrientAndScaleRetarget > 0)
		{
			const TArray<FTransform>& AuthoredOnRefSkeleton = SourceReferencePoseTransforms;

			for (const BoneTrackPair& BonePair : OrientAndScaleRetargetingPairs)
			{
				const FAttributeSetIndex BoneSetIndex(BonePair.AtomIndex);
				const FAttributeBindingIndex BoneBindingIndex = BoneSet.GetBindingIndex(BoneSetIndex);
				const FAttributeSetIndex TargetReferenceBoneSetIndex = TargetReferenceBoneSet.GetIndex(BoneBindingIndex);

				const int32 SourceSkeletonBoneIndex = BonePair.TrackIndex;

				if (AuthoredOnRefSkeleton.IsValidIndex(SourceSkeletonBoneIndex) && TargetReferenceBoneSet.IsValidIndex(TargetReferenceBoneSetIndex))
				{
					const FVector SourceSkelTrans = AuthoredOnRefSkeleton[SourceSkeletonBoneIndex].GetTranslation();

					// Use the incoming reference pose (populated with either a SkeletalMesh or Skeleton ref-skeleton).
					const FVector TargetSkelTrans = TargetReferenceBoneTransformsRaw[TargetReferenceBoneSetIndex.GetInt()].GetTranslation();

					// If translations are identical, we don't need to do any retargeting
					if (!SourceSkelTrans.Equals(TargetSkelTrans, BONE_TRANS_RT_ORIENT_AND_SCALE_PRECISION))
					{
						const float SourceSkelTransLength = SourceSkelTrans.Size();
						const float TargetSkelTransLength = TargetSkelTrans.Size();

						// this only works on non zero vectors.
						if (!FMath::IsNearlyZero(SourceSkelTransLength * TargetSkelTransLength))
						{
							const FVector SourceSkelTransDir = SourceSkelTrans / SourceSkelTransLength;
							const FVector TargetSkelTransDir = TargetSkelTrans / TargetSkelTransLength;

							const FQuat DeltaRotation = FQuat::FindBetweenNormals(SourceSkelTransDir, TargetSkelTransDir);
							const float Scale = TargetSkelTransLength / SourceSkelTransLength;

							TransformType& BoneTransform = BoneTransformsRaw[BoneSetIndex.GetInt()];

							const FVector AnimatedTranslation(BoneTransform.GetTranslation());
							// If Translation is not animated, we can just copy the TargetTranslation. No retargeting needs to be done.
							const FVector NewTranslation = (AnimatedTranslation - SourceSkelTrans).IsNearlyZero(BONE_TRANS_RT_ORIENT_AND_SCALE_PRECISION) ?
								TargetSkelTrans :
								DeltaRotation.RotateVector(AnimatedTranslation) * Scale;

							BoneTransform.SetTranslation(typename TransformType::Vector3Type(NewTranslation));
						}
					}
				}
			}
		}
	}

	// Indexed by EBoneTransformType
	static const FRetargetPoseTransformsFun RetargetPoseTransformsFunMap[NUM_BONE_TRANSFORM_TYPES] =
	{
		&RetargetPoseTransforms<FVQSTransformf>,
		&RetargetPoseTransforms<FVQSTransformd>,
		&RetargetPoseTransforms<FVQVTransformf>,
		&RetargetPoseTransforms<FVQVTransformd>,
	};

	void FRetargetingTools::RetargetPose(
		const TBoundValueMap<FBoneTransformAnimationAttribute>& TargetReferenceBoneTransforms,
		const FSkeletonRemapping& SourceToTargetRemapping,
		const BoneTrackArray& SkeletonRetargetingPairs,
		const BoneTrackArray& AnimScaleRetargetingPairs,
		const BoneTrackArray& AnimRelativeRetargetingPairs,
		const BoneTrackArray& OrientAndScaleRetargetingPairs,
		const TArray<FTransform>& SourceReferencePoseTransforms,
		TBoundValueMap<FBoneTransformAnimationAttribute>& OutBoneTransforms,
		const bool bIsBakedAdditive)
	{
		checkf(TargetReferenceBoneTransforms.GetTransformType() == EBoneTransformType::VQVd, TEXT("Unexpected bone transform type. Reference transforms should have the most degrees of freedom and the highest precision."));

		checkf((uint32)OutBoneTransforms.GetTransformType() < NUM_BONE_TRANSFORM_TYPES, TEXT("Unexpected format value."));

		const FRetargetPoseTransformsFun ImplFun = RetargetPoseTransformsFunMap[(uint8)OutBoneTransforms.GetTransformType()];
		(*ImplFun)(
			TargetReferenceBoneTransforms,
			SourceToTargetRemapping,
			SkeletonRetargetingPairs,
			AnimScaleRetargetingPairs,
			AnimRelativeRetargetingPairs,
			OrientAndScaleRetargetingPairs,
			SourceReferencePoseTransforms,
			bIsBakedAdditive,
			OutBoneTransforms);
	}
} // end namespace UE::UAF
