// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimSequenceBoundsSweep.h"

#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "Animation/MirrorDataTable.h"
#include "Animation/SkeletonRemapping.h"
#include "Animation/SkeletonRemappingRegistry.h"
#include "Animation/AnimCurveTypes.h"
#include "Animation/AttributesContainer.h"
#include "Animation/AttributesRuntime.h"
#include "BoneContainer.h"
#include "BonePose.h"
#include "Engine/SkinnedAsset.h"
#include "Hash/CityHash.h"
#include "Misc/MemStack.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "ReferenceSkeleton.h"
#include "AnimationRuntime.h"

bool FAnimSequenceMirrorSnapshot::CanResolve(
	const UMirrorDataTable* MirrorDataTable,
	const USkinnedAsset* SkinnedAsset)
{
	const USkeleton* Skeleton = SkinnedAsset ? SkinnedAsset->GetSkeleton() : nullptr;
	return MirrorDataTable && MirrorDataTable->MirrorAxis != EAxis::None && Skeleton && Skeleton->GetReferenceSkeleton().GetNum() > 0;
}

FAnimSequenceMirrorSnapshot FAnimSequenceMirrorSnapshot::Build(
	const UMirrorDataTable* MirrorDataTable,
	const USkinnedAsset* SkinnedAsset)
{
	FAnimSequenceMirrorSnapshot Snapshot;
	if (!CanResolve(MirrorDataTable, SkinnedAsset))
	{
		return Snapshot;
	}

	const USkeleton* Skeleton = SkinnedAsset->GetSkeleton();

	TCustomBoneIndexArray<FSkeletonPoseBoneIndex, FSkeletonPoseBoneIndex> MirrorBoneIndices;
	MirrorDataTable->FillMirrorBoneIndexes(Skeleton, MirrorBoneIndices);
	Snapshot.MirrorAxis = MirrorDataTable->MirrorAxis;
	Snapshot.SkeletonMirrorBoneIndices.Reserve(MirrorBoneIndices.Num());
	for (const FSkeletonPoseBoneIndex& MirrorBoneIndex : MirrorBoneIndices)
	{
		Snapshot.SkeletonMirrorBoneIndices.Add(MirrorBoneIndex.GetInt());
	}

	// The byte length covers the bone count and the axis seeds the hash, so any axis or partner edit changes the key.
	Snapshot.Key = CityHash64WithSeed(
		reinterpret_cast<const char*>(Snapshot.SkeletonMirrorBoneIndices.GetData()),
		Snapshot.SkeletonMirrorBoneIndices.Num() * sizeof(int32),
		static_cast<uint64>(Snapshot.MirrorAxis.GetValue()));
	return Snapshot;
}

int32 FAnimSequenceMirrorSnapshot::FindMirrorMeshBone(
	const FReferenceSkeleton& MeshRefSkeleton,
	const FReferenceSkeleton& SkeletonRefSkeleton,
	int32 MeshBoneIndex) const
{
	const int32 SkeletonBoneIndex = SkeletonRefSkeleton.FindBoneIndex(MeshRefSkeleton.GetBoneName(MeshBoneIndex));
	const int32 PartnerSkeletonIndex = SkeletonMirrorBoneIndices.IsValidIndex(SkeletonBoneIndex) ? SkeletonMirrorBoneIndices[SkeletonBoneIndex] : INDEX_NONE;
	return SkeletonRefSkeleton.IsValidIndex(PartnerSkeletonIndex)
		? MeshRefSkeleton.FindBoneIndex(SkeletonRefSkeleton.GetBoneName(PartnerSkeletonIndex))
		: INDEX_NONE;
}

namespace UE::Anim::Private
{
	struct FBoundsBody
	{
		int32 MeshBoneIndex = INDEX_NONE;
		const FKAggregateGeom* AggGeom = nullptr;
	};
}

bool BuildAnimSequencePhysicsBounds(
	UAnimSequence& Sequence,
	USkinnedAsset& SkinnedAsset,
	const FAnimSequenceBoundsSweepSettings& Settings,
	FBoxSphereBounds& OutBounds)
{
	using namespace UE::Anim::Private;

	TRACE_CPUPROFILER_EVENT_SCOPE(BuildAnimSequencePhysicsBounds);

	const FReferenceSkeleton& RefSkeleton = SkinnedAsset.GetRefSkeleton();
	const int32 NumMeshBones = RefSkeleton.GetRawBoneNum();
	const FAnimSequenceMirrorSnapshot* MirrorSnapshot = Settings.MirrorSnapshot;
	if (NumMeshBones == 0)
	{
		return false;
	}

	// Without a resolvable mirror table the renderer plays the sequence unmirrored, so sweep that pose instead.
	const bool bMirrored = Settings.bMirrored && MirrorSnapshot && MirrorSnapshot->IsValid();

	FVector3f BoundsMin(TNumericLimits<float>::Max());
	FVector3f BoundsMax(TNumericLimits<float>::Lowest());

	const UPhysicsAsset* PhysicsAsset = SkinnedAsset.GetPhysicsAsset();
	const bool bHasPhysicsAsset = PhysicsAsset != nullptr;

	// Resolve the bounds bodies to mesh bones once, rather than per sampled pose.
	TArray<FBoundsBody> Bodies;
	if (PhysicsAsset)
	{
		Bodies.Reserve(PhysicsAsset->BoundsBodies.Num());
		for (const int32 BodyIndex : PhysicsAsset->BoundsBodies)
		{
			if (!PhysicsAsset->SkeletalBodySetups.IsValidIndex(BodyIndex))
			{
				continue;
			}

			const USkeletalBodySetup* BodySetup = PhysicsAsset->SkeletalBodySetups[BodyIndex];
			const int32 MeshBoneIndex = BodySetup ? RefSkeleton.FindBoneIndex(BodySetup->BoneName) : INDEX_NONE;
			if (MeshBoneIndex != INDEX_NONE && MeshBoneIndex < NumMeshBones)
			{
				Bodies.Add(FBoundsBody{ MeshBoneIndex, &BodySetup->AggGeom });
			}
		}
	}
	else
	{
		// Without a physics asset the GPU cannot fit bounds, and bone pivots alone miss the skinned surface, so keep the mesh bounds.
		const FBoxSphereBounds AssetBounds = SkinnedAsset.GetBounds();
		BoundsMin = FVector3f(AssetBounds.Origin - AssetBounds.BoxExtent);
		BoundsMax = FVector3f(AssetBounds.Origin + AssetBounds.BoxExtent);
	}

	// A physics asset with no usable bounds bodies gives nothing to animate, so the asset bounds are the best available.
	if (bHasPhysicsAsset && Bodies.IsEmpty())
	{
		OutBounds = SkinnedAsset.GetBounds();
		return true;
	}

	// With bounds bodies the evaluated set is their ancestor closure, plus mirror partners and their ancestors
	// when mirrored. Without a physics asset every bone position contributes, so the whole skeleton is required.
	TArray<FBoneIndexType> BoneIndices;
	if (Bodies.IsEmpty() && !bHasPhysicsAsset)
	{
		BoneIndices.SetNumUninitialized(NumMeshBones);
		for (int32 MeshBoneIndex = 0; MeshBoneIndex < NumMeshBones; ++MeshBoneIndex)
		{
			BoneIndices[MeshBoneIndex] = static_cast<FBoneIndexType>(MeshBoneIndex);
		}
	}
	else
	{
		TBitArray<> ClosureMask(false, NumMeshBones);
		TArray<int32> ClosureBones;
		const auto AddWithAncestors = [&ClosureMask, &ClosureBones, &RefSkeleton](int32 MeshBoneIndex)
		{
			for (; MeshBoneIndex != INDEX_NONE && !ClosureMask[MeshBoneIndex]; MeshBoneIndex = RefSkeleton.GetParentIndex(MeshBoneIndex))
			{
				ClosureMask[MeshBoneIndex] = true;
				ClosureBones.Add(MeshBoneIndex);
			}
		};

		for (const FBoundsBody& Body : Bodies)
		{
			AddWithAncestors(Body.MeshBoneIndex);
		}

		const USkeleton* Skeleton = SkinnedAsset.GetSkeleton();
		if (bMirrored && Skeleton)
		{
			// Mirroring a bone reads its partner's pose. Closure bones grow while iterating so partner chains close.
			const FReferenceSkeleton& SkeletonRefSkeleton = Skeleton->GetReferenceSkeleton();
			for (int32 ClosureIndex = 0; ClosureIndex < ClosureBones.Num(); ++ClosureIndex)
			{
				const int32 PartnerMeshIndex = MirrorSnapshot->FindMirrorMeshBone(RefSkeleton, SkeletonRefSkeleton, ClosureBones[ClosureIndex]);
				if (PartnerMeshIndex != INDEX_NONE && PartnerMeshIndex < NumMeshBones)
				{
					AddWithAncestors(PartnerMeshIndex);
				}
			}
		}

		// Ascending order guarantees parents are evaluated before their children.
		for (TConstSetBitIterator<> It(ClosureMask); It; ++It)
		{
			BoneIndices.Add(static_cast<FBoneIndexType>(It.GetIndex()));
		}
	}

	FBoneContainer BoneContainer(BoneIndices, UE::Anim::FCurveFilterSettings(), SkinnedAsset);
	TArray<FCompactPoseBoneIndex> CompactBoneIndices;
	CompactBoneIndices.Reserve(BoneIndices.Num());
	for (const FBoneIndexType MeshBoneIndex : BoneIndices)
	{
		CompactBoneIndices.Add(BoneContainer.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshBoneIndex)));
	}

	const TArray<FTransform>& RefPose = RefSkeleton.GetRawRefBonePose();
	TCustomBoneIndexArray<FCompactPoseBoneIndex, FCompactPoseBoneIndex> CompactPoseMirrorBones;
	TCustomBoneIndexArray<FQuat, FCompactPoseBoneIndex> ComponentSpaceRefRotations;
	if (bMirrored)
	{
		TCustomBoneIndexArray<FSkeletonPoseBoneIndex, FSkeletonPoseBoneIndex> SkeletonMirrorBoneIndices;
		SkeletonMirrorBoneIndices.Reserve(MirrorSnapshot->SkeletonMirrorBoneIndices.Num());
		for (const int32 MirrorBoneIndex : MirrorSnapshot->SkeletonMirrorBoneIndices)
		{
			SkeletonMirrorBoneIndices.Add(FSkeletonPoseBoneIndex(MirrorBoneIndex));
		}

		UMirrorDataTable::FillCompactPoseMirrorBones(BoneContainer, SkeletonMirrorBoneIndices, CompactPoseMirrorBones);
		ComponentSpaceRefRotations.SetNumUninitialized(BoneContainer.GetCompactPoseNumBones());
		for (FCompactPoseBoneIndex BoneIndex(0); BoneIndex < BoneContainer.GetCompactPoseNumBones(); ++BoneIndex)
		{
			const FCompactPoseBoneIndex ParentBoneIndex = BoneContainer.GetParentBoneIndex(BoneIndex);
			const FQuat LocalRefRotation = BoneContainer.GetRefPoseTransform(BoneIndex).GetRotation();
			ComponentSpaceRefRotations[BoneIndex] = ParentBoneIndex.IsValid()
				? ComponentSpaceRefRotations[ParentBoneIndex] * LocalRefRotation
				: LocalRefRotation;
		}
	}

	TArray<FTransform> GlobalPose;
	GlobalPose.SetNumUninitialized(NumMeshBones);

	auto EvaluatePose = [&](double Time)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(BuildAnimSequencePhysicsBounds_Sample);

		// Some paths in the decompression code use mem stack, so make sure we put a mark here.
		FMemMark Mark(FMemStack::Get());

		FCompactPose AnimPose;
		FBlendedCurve AnimCurve;
		UE::Anim::FStackAttributeContainer AnimAttributes;
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(BuildAnimSequencePhysicsBounds_SetupPoseData);
			AnimPose.SetBoneContainer(&BoneContainer);
			AnimCurve.InitFrom(BoneContainer);
		}

		FAnimExtractContext ExtractionContext(Time);
		FAnimationPoseData AnimationPoseData(AnimPose, AnimCurve, AnimAttributes);
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(BuildAnimSequencePhysicsBounds_DecompressPose);
			Sequence.GetAnimationPose(AnimationPoseData, ExtractionContext);
		}

		if (Settings.RootMotionMode == EAnimSequenceRootMotionMode::Animated && !CompactBoneIndices.IsEmpty())
		{
			FTransform AnimatedRoot = Sequence.ExtractRootTrackTransform(ExtractionContext, &BoneContainer);
			const USkeleton* SourceSkeleton = Sequence.GetSkeleton();
			const USkeleton* TargetSkeleton = SkinnedAsset.GetSkeleton();
			const FSkeletonRemapping& SkeletonRemapping = UE::Anim::FSkeletonRemappingRegistry::Get().GetRemapping(SourceSkeleton, TargetSkeleton);
			if (SkeletonRemapping.IsValid() && SkeletonRemapping.RequiresReferencePoseRetarget())
			{
				AnimatedRoot = SkeletonRemapping.RetargetBoneTransformToTargetSkeleton(0, AnimatedRoot);
			}
			AnimationPoseData.GetPose()[CompactBoneIndices[0]] = AnimatedRoot;
		}

		if (bMirrored)
		{
			FAnimationRuntime::MirrorPose(
				AnimPose,
				MirrorSnapshot->MirrorAxis,
				CompactPoseMirrorBones,
				ComponentSpaceRefRotations);
		}

		{
			TRACE_CPUPROFILER_EVENT_SCOPE(BuildAnimSequencePhysicsBounds_BuildGlobalPose);
			for (int32 BoneIndexOffset = 0; BoneIndexOffset < BoneIndices.Num(); ++BoneIndexOffset)
			{
				const FBoneIndexType MeshBoneIndex = BoneIndices[BoneIndexOffset];
				const FCompactPoseBoneIndex CompactIndex = CompactBoneIndices[BoneIndexOffset];
				const int32 ParentIndex = RefSkeleton.GetParentIndex(MeshBoneIndex);
				if (ParentIndex != INDEX_NONE && ParentIndex < MeshBoneIndex)
				{
					GlobalPose[MeshBoneIndex] = AnimationPoseData.GetPose()[CompactIndex] * GlobalPose[ParentIndex];
				}
				else
				{
					GlobalPose[MeshBoneIndex] = Settings.RootMotionMode == EAnimSequenceRootMotionMode::Animated
						? AnimationPoseData.GetPose()[CompactIndex]
						: RefPose[MeshBoneIndex];
				}
			}
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(BuildAnimSequencePhysicsBounds_EvaluateBodyBounds);

		if (Bodies.IsEmpty())
		{
			if (bHasPhysicsAsset)
			{
				return;
			}

			for (const FBoneIndexType MeshBoneIndex : BoneIndices)
			{
				const FVector3f BonePosition(GlobalPose[MeshBoneIndex].GetTranslation());
				BoundsMin = FVector3f::Min(BoundsMin, BonePosition);
				BoundsMax = FVector3f::Max(BoundsMax, BonePosition);
			}
			return;
		}

		for (int32 BodyIndex = 0; BodyIndex < Bodies.Num(); ++BodyIndex)
		{
			const FTransform& BoneTransform = GlobalPose[Bodies[BodyIndex].MeshBoneIndex];
			const FBox BodyBounds = Bodies[BodyIndex].AggGeom->CalcAABB(BoneTransform);

			// A body without shapes has no extent; merging its empty box would add the component origin.
			if (!BodyBounds.IsValid)
			{
				continue;
			}

			BoundsMin = FVector3f::Min(BoundsMin, FVector3f(BodyBounds.Min));
			BoundsMax = FVector3f::Max(BoundsMax, FVector3f(BodyBounds.Max));
		}
	};

	const FFrameRate SamplingFrameRate = Sequence.GetSamplingFrameRate();
	const float PlayLength = Sequence.GetPlayLength();
	const int32 NumNativeFrames = FMath::Max(1, SamplingFrameRate.AsFrameTime(PlayLength).RoundToFrame().Value);

	TArray<double> SampleTimes;
	if (Settings.SampleFrameStep > 0)
	{
		const int32 FrameStep = FMath::Max(1, Settings.SampleFrameStep);
		SampleTimes.Reserve((NumNativeFrames + FrameStep - 1) / FrameStep);
		for (int32 FrameIndex = 0; FrameIndex < NumNativeFrames; FrameIndex += FrameStep)
		{
			SampleTimes.Add(SamplingFrameRate.AsSeconds(FFrameTime(FrameIndex)));
		}
	}
	else if ((Bodies.IsEmpty() && !bHasPhysicsAsset) || Settings.TargetSampleRate <= 0.0f || NumNativeFrames <= 2)
	{
		SampleTimes.Reserve(NumNativeFrames);
		for (int32 FrameIndex = 0; FrameIndex < NumNativeFrames; ++FrameIndex)
		{
			SampleTimes.Add(SamplingFrameRate.AsSeconds(FFrameTime(FrameIndex)));
		}
	}
	else
	{
		const int32 NumSamples = FMath::Clamp(FMath::CeilToInt(PlayLength * Settings.TargetSampleRate) + 1, 2, NumNativeFrames);
		SampleTimes.Reserve(NumSamples);
		for (int32 SampleIndex = 0; SampleIndex < NumSamples; ++SampleIndex)
		{
			SampleTimes.Add(static_cast<double>(PlayLength) * SampleIndex / FMath::Max(1, NumSamples - 1));
		}
	}

	for (int32 SampleIndex = 0; SampleIndex < SampleTimes.Num(); ++SampleIndex)
	{
		EvaluatePose(SampleTimes[SampleIndex]);
	}

	if (BoundsMin.X > BoundsMax.X || BoundsMin.Y > BoundsMax.Y || BoundsMin.Z > BoundsMax.Z)
	{
		return false;
	}

	OutBounds = FBoxSphereBounds(FBox(FVector(BoundsMin), FVector(BoundsMax)));
	return true;
}
