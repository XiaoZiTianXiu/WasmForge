// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/ValueRuntime/PoseValueBundleRetargetingTools.h"

#include "AnimationRuntime.h"
#include "Animation/Skeleton.h"
#include "Misc/MemStack.h"
#include "Engine/SkeletalMesh.h"
#include "Graph/AnimNext_LODPose.h"
#include "RemapPoseDataPool.h"
#include "ReferencePose.h"
#include "UAF/Attributes/TypedSetSchema.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "UAF/ValueRuntime/InteropUtils.h"

namespace UE::UAF
{
	namespace Private
	{
		// Converts the engine's per-bone translation retarget mode to the lightweight UAF mirror enum.
		// The static_asserts guarantee the two enums stay value-compatible (see UAFTranslationRetargetMode.h).
		static EUAFTranslationRetargetMode ToUAFTranslationRetargetMode(EBoneTranslationRetargetingMode::Type Mode)
		{
			static_assert((uint8)EBoneTranslationRetargetingMode::Animation == (uint8)EUAFTranslationRetargetMode::Animation, "EUAFTranslationRetargetMode out of sync with EBoneTranslationRetargetingMode");
			static_assert((uint8)EBoneTranslationRetargetingMode::Skeleton == (uint8)EUAFTranslationRetargetMode::Skeleton, "EUAFTranslationRetargetMode out of sync with EBoneTranslationRetargetingMode");
			static_assert((uint8)EBoneTranslationRetargetingMode::AnimationScaled == (uint8)EUAFTranslationRetargetMode::AnimationScaled, "EUAFTranslationRetargetMode out of sync with EBoneTranslationRetargetingMode");
			static_assert((uint8)EBoneTranslationRetargetingMode::AnimationRelative == (uint8)EUAFTranslationRetargetMode::AnimationRelative, "EUAFTranslationRetargetMode out of sync with EBoneTranslationRetargetingMode");
			static_assert((uint8)EBoneTranslationRetargetingMode::OrientAndScale == (uint8)EUAFTranslationRetargetMode::OrientAndScale, "EUAFTranslationRetargetMode out of sync with EBoneTranslationRetargetingMode");
			return static_cast<EUAFTranslationRetargetMode>(static_cast<uint8>(Mode));
		}

		// Mesh-space bind rotations of the source reference pose, parents sort before children.
		static void BuildSourceMeshSpaceRotations(const FReferencePose& SourceRefPose, TArray<FQuat>& OutRotations)
		{
			const TArrayView<const FBoneIndexType> ParentMap = SourceRefPose.GetLODBoneIndexToParentLODBoneIndexMap(0);
			const int32 NumBones = ParentMap.Num();

			OutRotations.SetNumUninitialized(NumBones);
			for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
			{
				const FBoneIndexType ParentIndex = ParentMap[BoneIndex];
				const FQuat LocalRotation = SourceRefPose.GetRefPoseRotation(BoneIndex);
				OutRotations[BoneIndex] = (ParentIndex != INVALID_BONE_INDEX) ? OutRotations[ParentIndex] * LocalRotation : LocalRotation;
			}
		}

		// Mesh-space bind rotations of a named set's defaults, parents sort before children.
		static void BuildSetMeshSpaceRotations(
			const FTypedSetSchema& BoneSet,
			const TBoundValueMap<FBoneTransformAnimationAttribute>& BindBones,
			TArray<FQuat>& OutRotations)
		{
			// Map indices are aligned with set indices and parents sort before children by construction.
			// Guard the parent read anyway: a set index beyond the map would read out of bounds and a
			// forward reference would read an uninitialized slot in this array.
			const int32 NumBones = BindBones.Num();

			OutRotations.SetNumUninitialized(NumBones);
			for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
			{
				const FAttributeSetIndex ParentIndex = BoneSet.GetParentIndex(FAttributeSetIndex(BoneIndex));
				const FQuat LocalRotation = BindBones.GetValue(FAttributeSetIndex(BoneIndex)).Value.GetRotation();
				const bool bHasParentRotation = ParentIndex.IsValid() && ParentIndex.GetInt() < BoneIndex;
				OutRotations[BoneIndex] = bHasParentRotation ? OutRotations[ParentIndex.GetInt()] * LocalRotation : LocalRotation;
			}
		}

		// Appends the cached entries for a single joined source/target bone pair. The caller resolves bone
		// identity, hierarchy and retarget mode, this holds the retargeting math shared by every source type.
		static void AddRetargetEntries(
			const int32 TargetBoneIndex,
			const EUAFTranslationRetargetMode Mode,
			const FTransform& SourceBindTransform,
			const FTransform& TargetBindTransform,
			const FQuat& SourceParentMeshRotation,
			const FQuat& TargetParentMeshRotation,
			FPoseValueBundleRetargetData& OutData)
		{
			// Bind orientation correction (see FSkeletonRemapping):
			//   ParentDelta = Inverse(TargetParentMeshRotation) * SourceParentMeshRotation
			//   LocalDelta = Inverse(SourceBindRotation) * Inverse(SourceParentMeshRotation) * TargetParentMeshRotation * TargetBindRotation
			// Applied during evaluation as: CorrectedRotation = ParentDelta * AnimatedRotation * LocalDelta
			const FQuat ParentDelta = TargetParentMeshRotation.Inverse() * SourceParentMeshRotation;
			const FQuat LocalDelta = SourceBindTransform.GetRotation().Inverse() * SourceParentMeshRotation.Inverse() * TargetParentMeshRotation * TargetBindTransform.GetRotation();

			const bool bNeedsRotationCorrection = !ParentDelta.Equals(FQuat::Identity) || !LocalDelta.Equals(FQuat::Identity);
			if (bNeedsRotationCorrection)
			{
				// Skeleton-mode translations get replaced with the target bind translation, no need to rotate them
				OutData.RotationEntries.Add({ TargetBoneIndex, Mode != EUAFTranslationRetargetMode::Skeleton, ParentDelta, LocalDelta });
			}

			if (Mode == EUAFTranslationRetargetMode::Animation)
			{
				// Translation comes straight from the animation data, nothing else to fix up
				return;
			}

			// The translation modes below run after the rotation correction, so their deltas must be
			// computed against the source bind expressed in the target orientation frame
			const FTransform CorrectedSourceBind = bNeedsRotationCorrection
				? FTransform(
					ParentDelta * SourceBindTransform.GetRotation() * LocalDelta,
					ParentDelta.RotateVector(SourceBindTransform.GetTranslation()),
					SourceBindTransform.GetScale3D())
				: SourceBindTransform;

			switch (Mode)
			{
				case EUAFTranslationRetargetMode::Skeleton:
				{
					OutData.SkeletonEntries.Add({ TargetBoneIndex, TargetBindTransform.GetTranslation() });
					break;
				}

				case EUAFTranslationRetargetMode::AnimationScaled:
				{
					// Rotation preserves length, the raw source bind length is fine here
					const FVector::FReal SourceLength = SourceBindTransform.GetTranslation().Size();
					if (SourceLength > UE_KINDA_SMALL_NUMBER)
					{
						const FVector::FReal Ratio = TargetBindTransform.GetTranslation().Size() / SourceLength;
						if (!FMath::IsNearlyEqual(Ratio, 1.0))
						{
							OutData.AnimScaleEntries.Add({ TargetBoneIndex, Ratio });
						}
					}
					break;
				}

				case EUAFTranslationRetargetMode::AnimationRelative:
				{
					// Identical bind poses produce an identity delta, skip those bones entirely
					if (!CorrectedSourceBind.Equals(TargetBindTransform))
					{
						OutData.AnimRelativeEntries.Add({
							TargetBoneIndex,
							CorrectedSourceBind.GetRotation().Inverse() * TargetBindTransform.GetRotation(),
							TargetBindTransform.GetTranslation() - CorrectedSourceBind.GetTranslation(),
							TargetBindTransform.GetScale3D() * CorrectedSourceBind.GetSafeScaleReciprocal(CorrectedSourceBind.GetScale3D()) });
					}
					break;
				}

				case EUAFTranslationRetargetMode::OrientAndScale:
				{
					const FVector SourceBindTranslation = CorrectedSourceBind.GetTranslation();
					const FVector TargetBindTranslation = TargetBindTransform.GetTranslation();
					if (SourceBindTranslation.Equals(TargetBindTranslation, BONE_TRANS_RT_ORIENT_AND_SCALE_PRECISION))
					{
						break;
					}

					// Orientation deltas require non-zero bind translations. Each length is tested
					// individually, a product test would pass for a near-zero source paired with a
					// large target and then divide by the near-zero source length below.
					const FVector::FReal SourceLength = SourceBindTranslation.Size();
					const FVector::FReal TargetLength = TargetBindTranslation.Size();
					if (FMath::IsNearlyZero(SourceLength) || FMath::IsNearlyZero(TargetLength))
					{
						break;
					}

					OutData.OrientAndScaleEntries.Add({
						TargetBoneIndex,
						FQuat::FindBetweenNormals(SourceBindTranslation / SourceLength, TargetBindTranslation / TargetLength),
						TargetLength / SourceLength,
						SourceBindTranslation,
						TargetBindTranslation });
					break;
				}

				default:
				{
					break;
				}
			}
		}
	}

	bool FPoseValueBundleRetargetData::IsBuiltFor(const FReferencePose& InSourceRefPose, const FNamedSetSchema& InTargetNamedSet) const
	{
		// The mesh weak pointer and the serial number guard against a reference pose that is re-initialized or updated in place at the same address.
		return SourceId == &InSourceRefPose
			&& SourceMesh == InSourceRefPose.SkeletalMesh
			&& SourceRefPoseSerialNumber == InSourceRefPose.GetSerialNumber()
			&& TargetNamedSet == &InTargetNamedSet;
	}

	bool FPoseValueBundleRetargetData::IsBuiltFor(const FNamedSetSchema& InSourceNamedSet, const FNamedSetSchema& InTargetNamedSet) const
	{
		return SourceId == &InSourceNamedSet
			&& TargetNamedSet == &InTargetNamedSet;
	}

	void FPoseValueBundleRetargetData::Reset()
	{
		RotationEntries.Reset();
		SkeletonEntries.Reset();
		AnimScaleEntries.Reset();
		AnimRelativeEntries.Reset();
		OrientAndScaleEntries.Reset();
		SourceId = nullptr;
		SourceMesh = nullptr;
		SourceRefPoseSerialNumber = 0;
		TargetNamedSet = nullptr;
	}

	void FPoseValueBundleRetargetingTools::BuildRetargetData(
		const FReferencePose& SourceRefPose,
		const FNamedSetSchema& TargetNamedSet,
		FPoseValueBundleRetargetData& OutData)
	{
		OutData.Reset();
		OutData.SourceId = &SourceRefPose;
		OutData.SourceMesh = SourceRefPose.SkeletalMesh;
		OutData.SourceRefPoseSerialNumber = SourceRefPose.GetSerialNumber();
		OutData.TargetNamedSet = &TargetNamedSet;

		const FTypedSetSchema* BoneSet = TargetNamedSet.FindTypedSet<FBoneTransformAnimationAttribute>();
		const FPoseValueBundle& TargetBindPose = TargetNamedSet.GetDefaultAttributeValues();
		const TBoundValueMap<FBoneTransformAnimationAttribute>* TargetBindBones = TargetBindPose.FindBoneTransforms();
		const TConstArrayView<EUAFTranslationRetargetMode> RetargetModes = TargetNamedSet.GetDefaultRetargetModes();

		if (BoneSet == nullptr || TargetBindBones == nullptr || RetargetModes.IsEmpty())
		{
			return;
		}

		// Mesh-space bind rotations drive the bind orientation correction (FSkeletonRemapping equivalent)
		TArray<FQuat> SourceMeshRotations;
		TArray<FQuat> TargetMeshRotations;
		Private::BuildSourceMeshSpaceRotations(SourceRefPose, SourceMeshRotations);
		Private::BuildSetMeshSpaceRotations(*BoneSet, *TargetBindBones, TargetMeshRotations);

		const TArrayView<const FBoneIndexType> SourceParentMap = SourceRefPose.GetLODBoneIndexToParentLODBoneIndexMap(0);

		// The target skeleton can defer retarget modes to the source skeleton (compatible skeleton workflow)
		const USkeleton* SourceModeSkeleton = TargetNamedSet.GetUseSourceRetargetModes() ? SourceRefPose.GetSkeletonAsset() : nullptr;

		const int32 NumBones = FMath::Min(TargetBindBones->Num(), RetargetModes.Num());
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			// Join source and target bones by name, bones missing in the source keep their remapped value
			const FName BoneName = BoneSet->GetName(FAttributeSetIndex(BoneIndex));
			const FBoneIndexType SourceBoneIndex = SourceRefPose.FindLODBoneIndexFromBoneName(BoneName);
			if (SourceBoneIndex == INVALID_BONE_INDEX)
			{
				continue;
			}

			EUAFTranslationRetargetMode Mode = RetargetModes[BoneIndex];
			if (SourceModeSkeleton)
			{
				const FBoneIndexType SourceSkeletonBoneIndex = SourceRefPose.GetSkeletonBoneIndexFromLODBoneIndex(SourceBoneIndex);
				if (SourceSkeletonBoneIndex != INVALID_BONE_INDEX)
				{
					Mode = Private::ToUAFTranslationRetargetMode(SourceModeSkeleton->GetBoneTranslationRetargetingMode(SourceSkeletonBoneIndex, /*bDisableRetargeting*/ false));
				}
			}

			const FBoneIndexType SourceParentIndex = SourceParentMap[SourceBoneIndex];
			const FAttributeSetIndex TargetParentIndex = BoneSet->GetParentIndex(FAttributeSetIndex(BoneIndex));

			// A set root joined to a non-root source bone was synthesized in model space by the remap
			// (see FRemapPoseData::RemapBones), local-space retargeting does not apply to it.
			// This also guards sparse sets where a bone's parent is missing and no reliable mesh-space frame exists.
			if (!TargetParentIndex.IsValid() && SourceParentIndex != INVALID_BONE_INDEX)
			{
				continue;
			}

			Private::AddRetargetEntries(
				BoneIndex,
				Mode,
				SourceRefPose.GetRefPoseTransform(SourceBoneIndex),
				TargetBindBones->GetValue(FAttributeSetIndex(BoneIndex)).Value,
				(SourceParentIndex != INVALID_BONE_INDEX) ? SourceMeshRotations[SourceParentIndex] : FQuat::Identity,
				(TargetParentIndex.IsValid() && TargetParentIndex.GetInt() < TargetMeshRotations.Num()) ? TargetMeshRotations[TargetParentIndex.GetInt()] : FQuat::Identity,
				OutData);
		}
	}

	void FPoseValueBundleRetargetingTools::BuildRetargetData(
		const FNamedSetSchema& SourceNamedSet,
		const FNamedSetSchema& TargetNamedSet,
		FPoseValueBundleRetargetData& OutData)
	{
		OutData.Reset();
		OutData.SourceId = &SourceNamedSet;
		OutData.TargetNamedSet = &TargetNamedSet;

		const FTypedSetSchema* SourceBoneSet = SourceNamedSet.FindTypedSet<FBoneTransformAnimationAttribute>();
		const FTypedSetSchema* TargetBoneSet = TargetNamedSet.FindTypedSet<FBoneTransformAnimationAttribute>();
		const FPoseValueBundle& SourceBindPose = SourceNamedSet.GetDefaultAttributeValues();
		const FPoseValueBundle& TargetBindPose = TargetNamedSet.GetDefaultAttributeValues();
		const TBoundValueMap<FBoneTransformAnimationAttribute>* SourceBindBones = SourceBindPose.FindBoneTransforms();
		const TBoundValueMap<FBoneTransformAnimationAttribute>* TargetBindBones = TargetBindPose.FindBoneTransforms();
		const TConstArrayView<EUAFTranslationRetargetMode> RetargetModes = TargetNamedSet.GetDefaultRetargetModes();

		if (SourceBoneSet == nullptr || TargetBoneSet == nullptr || SourceBindBones == nullptr || TargetBindBones == nullptr || RetargetModes.IsEmpty())
		{
			return;
		}

		// Mesh-space bind rotations drive the bind orientation correction (FSkeletonRemapping equivalent)
		TArray<FQuat> SourceMeshRotations;
		TArray<FQuat> TargetMeshRotations;
		Private::BuildSetMeshSpaceRotations(*SourceBoneSet, *SourceBindBones, SourceMeshRotations);
		Private::BuildSetMeshSpaceRotations(*TargetBoneSet, *TargetBindBones, TargetMeshRotations);

		// A named set has no skeleton asset, so the target's baked modes are always used here.
		// Deferring retarget modes to the source (compatible skeleton workflow) is not supported.
		const int32 NumBones = FMath::Min(TargetBindBones->Num(), RetargetModes.Num());
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			// Join source and target bones by name, bones missing in the source keep their remapped value
			const FName BoneName = TargetBoneSet->GetName(FAttributeSetIndex(BoneIndex));
			const FAttributeSetIndex SourceBoneIndex = SourceBoneSet->FindIndex(BoneName);
			if (!SourceBoneIndex.IsValid() || SourceBoneIndex.GetInt() >= SourceBindBones->Num())
			{
				continue;
			}

			const FAttributeSetIndex SourceParentIndex = SourceBoneSet->GetParentIndex(SourceBoneIndex);
			const FAttributeSetIndex TargetParentIndex = TargetBoneSet->GetParentIndex(FAttributeSetIndex(BoneIndex));

			// A set root joined to a non-root source bone was synthesized in model space by the remap
			// (see FRemapPoseData::RemapBones), local-space retargeting does not apply to it.
			// This also guards sparse sets where a bone's parent is missing and no reliable mesh-space frame exists.
			if (!TargetParentIndex.IsValid() && SourceParentIndex.IsValid())
			{
				continue;
			}

			Private::AddRetargetEntries(
				BoneIndex,
				RetargetModes[BoneIndex],
				SourceBindBones->GetValue(SourceBoneIndex).Value,
				TargetBindBones->GetValue(FAttributeSetIndex(BoneIndex)).Value,
				(SourceParentIndex.IsValid() && SourceParentIndex.GetInt() < SourceMeshRotations.Num()) ? SourceMeshRotations[SourceParentIndex.GetInt()] : FQuat::Identity,
				(TargetParentIndex.IsValid() && TargetParentIndex.GetInt() < TargetMeshRotations.Num()) ? TargetMeshRotations[TargetParentIndex.GetInt()] : FQuat::Identity,
				OutData);
		}
	}

	void FPoseValueBundleRetargetingTools::RetargetTranslation(
		const FPoseValueBundleRetargetData& RetargetData,
		const bool bIsAdditive,
		FPoseValueBundle& InOutPose)
	{
		TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = InOutPose.FindBoneTransforms();
		if (BoneTransforms == nullptr)
		{
			return;
		}

		// The bone transform map stores compact VQS/VQV transforms, so values must be read and written
		// through the coercing accessors. Frame scratch memory avoids a heap allocation per evaluation.
		FMemMark Mark(FMemStack::Get());
		TArray<FBoneTransformAnimationAttribute, TMemStackAllocator<>> Bones;
		Bones.SetNum(BoneTransforms->Num());
		for (int32 BoneIndex = 0; BoneIndex < Bones.Num(); ++BoneIndex)
		{
			Bones[BoneIndex] = BoneTransforms->GetValue(FAttributeSetIndex(BoneIndex));
		}

		const int32 NumBones = BoneTransforms->Num();

		// Entries are sorted ascending, indices beyond the pose belong to a more detailed LOD.
		// The rotation correction runs first so the translation modes operate in the target orientation frame.
		for (const FPoseValueBundleRetargetData::FRotationEntry& Entry : RetargetData.RotationEntries)
		{
			if (Entry.BoneIndex >= NumBones)
			{
				break;
			}

			// Additive rotations are deltas, the rest pose terms cancel out to ParentDelta.Inverse()
			FTransform& BoneTransform = Bones[Entry.BoneIndex].Value;
			const FQuat LocalDelta = bIsAdditive ? Entry.ParentDelta.Inverse() : Entry.LocalDelta;
			BoneTransform.SetRotation(Entry.ParentDelta * BoneTransform.GetRotation() * LocalDelta);
			BoneTransform.NormalizeRotation();

			if (Entry.bRotateTranslation)
			{
				BoneTransform.SetTranslation(Entry.ParentDelta.RotateVector(BoneTransform.GetTranslation()));
			}
		}

		for (const FPoseValueBundleRetargetData::FSkeletonEntry& Entry : RetargetData.SkeletonEntries)
		{
			if (Entry.BoneIndex >= NumBones)
			{
				break;
			}

			// Additive deltas are relative to the bind pose, so the fixed bind translation cancels out to zero
			Bones[Entry.BoneIndex].Value.SetTranslation(bIsAdditive ? FVector::ZeroVector : Entry.TargetBindTranslation);
		}

		for (const FPoseValueBundleRetargetData::FAnimScaleEntry& Entry : RetargetData.AnimScaleEntries)
		{
			if (Entry.BoneIndex >= NumBones)
			{
				break;
			}

			Bones[Entry.BoneIndex].Value.ScaleTranslation(Entry.Ratio);
		}

		if (!bIsAdditive)
		{
			for (const FPoseValueBundleRetargetData::FAnimRelativeEntry& Entry : RetargetData.AnimRelativeEntries)
			{
				if (Entry.BoneIndex >= NumBones)
				{
					break;
				}

				// Apply the bind pose delta as if it were an additive on top of the animated transform
				FTransform& BoneTransform = Bones[Entry.BoneIndex].Value;
				BoneTransform.SetRotation(BoneTransform.GetRotation() * Entry.DeltaRotation);
				BoneTransform.SetTranslation(BoneTransform.GetTranslation() + Entry.DeltaTranslation);
				BoneTransform.SetScale3D(BoneTransform.GetScale3D() * Entry.DeltaScale);
				BoneTransform.NormalizeRotation();
			}

			for (const FPoseValueBundleRetargetData::FOrientAndScaleEntry& Entry : RetargetData.OrientAndScaleEntries)
			{
				if (Entry.BoneIndex >= NumBones)
				{
					break;
				}

				FTransform& BoneTransform = Bones[Entry.BoneIndex].Value;
				const FVector AnimatedTranslation = BoneTransform.GetTranslation();

				// Unanimated translations can take the target bind translation directly
				const FVector NewTranslation = (AnimatedTranslation - Entry.SourceBindTranslation).IsNearlyZero(BONE_TRANS_RT_ORIENT_AND_SCALE_PRECISION)
					? Entry.TargetBindTranslation
					: Entry.DeltaRotation.RotateVector(AnimatedTranslation) * Entry.Scale;

				BoneTransform.SetTranslation(NewTranslation);
			}
		}

		for (int32 BoneIndex = 0; BoneIndex < Bones.Num(); ++BoneIndex)
		{
			BoneTransforms->SetValue(FAttributeSetIndex(BoneIndex), Bones[BoneIndex]);
		}
	}

	bool FPoseValueBundleRetargetingTools::RetargetTranslation(
		const FPoseValueBundleRetargetData& RetargetData,
		const FAnimNextGraphLODPose& SourcePose,
		const FReferencePose& TargetRefPose,
		FPoseValueBundle& OutPose)
	{
		const FLODPoseHeap& SourceBones = SourcePose.LODPose;
		TBoundValueMap<FBoneTransformAnimationAttribute>* TargetBones = OutPose.FindBoneTransforms();
		if (!SourceBones.IsValid() || SourceBones.LODLevel < 0 || SourceBones.IsMeshSpaceAdditive()
			|| !TargetRefPose.IsValid() || TargetBones == nullptr || OutPose.IsAdditive() != SourceBones.IsAdditive()
			|| OutPose.GetValueSpace().GetType() != EValueSpaceType::Local
			|| !RetargetData.IsBuiltFor(SourceBones.GetRefPose(), OutPose.GetNamedSet())
			|| OutPose.GetNamedSet().GetDefaultRetargetModes().IsEmpty())
		{
			return false;
		}

		const FReferencePose& SourceRefPose = SourceBones.GetRefPose();
		const bool bNeedsRemap = FRemapPoseDataPool::NeedsRemapping(SourceRefPose, TargetRefPose);
		const int32 TargetLOD = bNeedsRemap ? TargetRefPose.GetSourceLODLevel() : SourceBones.LODLevel;
		if (!SourceRefPose.LODNumBones.IsValidIndex(SourceBones.LODLevel)
			|| !TargetRefPose.LODNumBones.IsValidIndex(TargetLOD)
			|| TargetRefPose.LODBoneIndexToSkeletonBoneIndexMapPerLOD.IsEmpty()
			|| !SourceRefPose.LODBoneIndexToParentLODBoneIndexMapPerLOD.IsValidIndex(SourceRefPose.IsFastPath() ? 0 : SourceBones.LODLevel)
			|| !TargetRefPose.LODBoneIndexToMeshBoneIndexMapPerLOD.IsValidIndex(TargetRefPose.IsFastPath() ? 0 : TargetLOD))
		{
			return false;
		}
		const int32 NumSourceBones = SourceBones.GetNumBones();
		const int32 NumTargetBones = TargetRefPose.GetNumBonesForLOD(TargetLOD);
		if (NumSourceBones > SourceBones.LocalTransformsView.Num()
			|| NumSourceBones > SourceRefPose.LODBoneIndexToParentLODBoneIndexMapPerLOD[SourceRefPose.IsFastPath() ? 0 : SourceBones.LODLevel].Num()
			|| NumTargetBones > TargetRefPose.LODBoneIndexToSkeletonBoneIndexMapPerLOD[0].Num()
			|| NumTargetBones > TargetRefPose.LODBoneIndexToMeshBoneIndexMapPerLOD[TargetRefPose.IsFastPath() ? 0 : TargetLOD].Num())
		{
			return false;
		}

		const FRemapPoseData* RemapData = nullptr;
		if (bNeedsRemap)
		{
			const USkeletalMesh* SourceMesh = SourceRefPose.SkeletalMesh.Get();
			const USkeletalMesh* TargetMesh = TargetRefPose.SkeletalMesh.Get();
			if (SourceMesh == nullptr || SourceMesh->GetSkeleton() == nullptr || TargetMesh == nullptr
				|| SourceBones.LODLevel >= SourceMesh->GetLODNum() || TargetLOD >= TargetMesh->GetLODNum())
			{
				return false;
			}
			RemapData = &FRemapPoseDataPool::Get().GetRemapData(SourceRefPose, TargetRefPose);
		}

		FMemMark Mark(FMemStack::Get());
		if (RemapData != nullptr)
		{
			FLODPoseStack RemappedPose(TargetRefPose, TargetLOD, /*bSetRefPose=*/true, SourceBones.IsAdditive());
			RemappedPose.Flags = SourceBones.Flags;
			// The remapper's SoA path assumes nonempty buffers. Empty LODs keep their defaults.
			if (NumSourceBones > 0 && NumTargetBones > 0)
			{
				RemapData->RemapBones(SourceBones, RemappedPose);
			}
			ConvertBones(RemappedPose, OutPose);
		}
		else
		{
			ConvertBones(SourceBones, OutPose);
		}

		RetargetTranslation(RetargetData, SourceBones.IsAdditive(), OutPose);
		return true;
	}
} // namespace UE::UAF
