// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimOps/UAFMirrorAnimOp.h"

#include "UAF/PoseAttribute/UAFPoseAttributeRequest.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequestComponent.h"

#include "Animation/MirrorDataTable.h"
#include "Animation/Skeleton.h"
#include "AnimationRuntime.h"
#include "Animation/AnimRootMotionProvider.h"
#include "Engine/SkeletalMesh.h"
#include "UAF/AnimOpCore/UAFAnimOpNotifyEvaluator.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "Logging/StructuredLog.h"

namespace UE::UAF
{
	FUAFMirrorAnimOp::FUAFMirrorAnimOp()
		: FUAFAnimOp(1, 1)
	{
		InitializeAs<FUAFMirrorAnimOp>();
	}

	void FUAFMirrorAnimOp::Initialize(TObjectPtr<UMirrorDataTable> InMirrorDataTable, bool bInShouldMirror, bool bInShouldMirrorBones, bool bInShouldMirrorCurves, bool bInShouldMirrorAttributes)
	{
		MirrorDataTable = InMirrorDataTable;
		bShouldMirror = bInShouldMirror;
		bShouldMirrorBones = bInShouldMirrorBones;
		bShouldMirrorCurves = bInShouldMirrorCurves;
		bShouldMirrorAttributes = bInShouldMirrorAttributes;
	}

	void FUAFMirrorAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ShouldMirror", bShouldMirror);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ShouldMirrorBones", bShouldMirrorBones);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ShouldMirrorCurves", bShouldMirrorCurves);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ShouldMirrorAttributes", bShouldMirrorAttributes);
		UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "MirrorDataTable", MirrorDataTable.Get());

		const FPoseValueBundleCoWRef* PoseRefPtr = Evaluator.GetEvaluationStack().Peek();
		check(PoseRefPtr != nullptr);
		
		// Can't / shouldn't do mirror pass — pass through unchanged.
		if (!bShouldMirror || !MirrorDataTable)
		{
			return;
		}

		if (PoseRefPtr->Get().IsEmpty())
		{
			UE_LOGFMT(LogAnimation, Error, "FUAFMirrorAnimOp::EvaluateValues - Input is empty.");
			return;
		}

		// Additive poses are not supported — reset to additive identity to make the issue obvious.
		if (PoseRefPtr->Get().IsAdditive())
		{
			UE_LOGFMT(LogAnimation, Warning, "FUAFMirrorAnimOp::EvaluateValues - Mirroring an additive pose is not supported.");
			
			FPoseValueBundleCoWRef PoseRef = Evaluator.GetEvaluationStack().Pop();
			FPoseValueBundle& MutablePose = PoseRef.GetMutable();
			
			MutablePose.InitPoseWithValueSpace(MutablePose.GetValueSpace());
			Evaluator.GetEvaluationStack().Push(MoveTemp(PoseRef));
			
			return;
		}

		const FUAFAnimOpValueEvaluationContext& EvalContext = Evaluator.GetActiveEvaluationContext();
		const USkeletalMesh* SkeletalMesh = EvalContext.GetSkeletalMesh();

		EnsureCache(SkeletalMesh);

		if (!Cache.IsValid())
		{
			// Cache build failed (no skeletal mesh or missing skeleton) — pass through unchanged.
			return;
		}

		// Copy only now that we know we will mutate.
		FPoseValueBundleCoWRef PoseRef = Evaluator.GetEvaluationStack().Pop();
		FPoseValueBundle& MutablePose = PoseRef.GetMutable();
		const USkeleton* Skeleton = SkeletalMesh ? SkeletalMesh->GetSkeleton() : EvalContext.GetSkeleton();

		if (bShouldMirrorBones && Skeleton)
		{
			MirrorBones(MutablePose, Skeleton);
		}

		if (bShouldMirrorCurves)
		{
			MirrorCurves(MutablePose);
		}

		if (bShouldMirrorAttributes && Skeleton)
		{
			MirrorAttributes(MutablePose, Skeleton);
		}

		Evaluator.GetEvaluationStack().Push(MoveTemp(PoseRef));
	}

	void FUAFMirrorAnimOp::EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator)
	{
		// We shouldn't or can't do mirror pass so just skip.
		if (!bShouldMirror || !MirrorDataTable)
		{
			return;
		}
		
		// Notifies are tied to bone mirroring
		if (!bShouldMirrorBones)
		{
			return;
		}
		
		for (FUAFNotifyDispatchEntry& NotifyEntry : Evaluator.GetNotifies())
		{
			NotifyEntry.Ref.SetMirrorDataTable(MirrorDataTable);
		}
	}

	void FUAFMirrorAnimOp::EvaluateSynchronization(FUAFAnimOpSyncEvaluator& Synchronization)
	{
		// We shouldn't or can't do mirror pass so just skip.
		if (!bShouldMirror || !MirrorDataTable)
		{
			return;
		}
		
		// Sync markers are tied to bone mirroring
		if (!bShouldMirrorBones)
		{
			return;
		}
		
		// @todo: Synchronization mirroring is to be determined, FUAFAnimOpSyncEvaluator is only forward declared at the moment.
	}

	bool FUAFMirrorAnimOpCache::IsUpToDate(const USkeletalMesh* InSkeletalMesh, const UMirrorDataTable* InMirrorTable, const FGuid& InSkeletonGuid, const FGuid& InVirtualBoneGuid) const
	{
		return CachedSkeletalMesh == InSkeletalMesh
			&& CachedMirrorTable == InMirrorTable
			&& CachedSkeletonGuid == InSkeletonGuid
			&& CachedVirtualBoneGuid == InVirtualBoneGuid;
	}

	void FUAFMirrorAnimOp::EnsureCache(const USkeletalMesh* SkeletalMesh)
	{
		if (!SkeletalMesh || !MirrorDataTable)
		{
			Cache.Clear();
			return;
		}

		const USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
		if (!Skeleton)
		{
			Cache.Clear();
			UE_LOGFMT(LogAnimation, Warning, "FUAFMirrorAnimOp::EnsureCache - SkeletalMesh has no Skeleton.");
			return;
		}

		// The cache is indexed by skeleton bone, so it is stale after a skeleton hierarchy change
		const FGuid SkeletonGuid = Skeleton->GetGuid();
		const FGuid VirtualBoneGuid = Skeleton->GetVirtualBoneGuid();
		if (Cache.IsUpToDate(SkeletalMesh, MirrorDataTable, SkeletonGuid, VirtualBoneGuid))
		{
			return; // Still valid
		}

		const FReferenceSkeleton& RefSkel = Skeleton->GetReferenceSkeleton();
		const int32 NumBones = RefSkel.GetNum();

		// The ref rotation build writes the root bone, so a skeleton with no bones cannot have a cache.
		// An empty bone map makes the cache invalid, and the mirror pass then leaves the pose unchanged.
		if (NumBones == 0)
		{
			Cache.Clear();
			return;
		}

		// Build bone cache.
		{
			TCustomBoneIndexArray<FSkeletonPoseBoneIndex, FSkeletonPoseBoneIndex> MirrorBoneIndexes;
			MirrorDataTable->FillMirrorBoneIndexes(Skeleton, MirrorBoneIndexes);

			Cache.SkeletonBoneIndexToMirroredMap.SetNumUninitialized(NumBones);
			for (int32 i = 0; i < NumBones; ++i)
			{
				Cache.SkeletonBoneIndexToMirroredMap[i] = MirrorBoneIndexes[FSkeletonPoseBoneIndex(i)].GetInt();
			}
		}

		// Ref rotations are needed for local-space bone mirroring math (bones and bone-indexed transform attributes).
		// Build them whatever the channel flags are. The up-to-date check ignores the flags, so a channel that turns on
		// later uses this data, and it must match the size of the bone map.
		{
			const TArray<FTransform>& RefBonePose = RefSkel.GetRefBonePose();
			Cache.MeshSpaceRefRotations.SetNumUninitialized(NumBones);

			// Root bone, already in mesh space (no parent)
			Cache.MeshSpaceRefRotations[0] = RefBonePose.IsValidIndex(0) ? RefBonePose[0].GetRotation() : FQuat::Identity;
			Cache.MeshSpaceRefRotations[0].Normalize();

			// Children, skeleton bones are ordered parent-before-child so this is safe
			for (int32 i = 1; i < NumBones; ++i)
			{
				const int32 ParentIdx = RefSkel.GetParentIndex(i);
				const FQuat ParentMeshRot = (ParentIdx >= 0) ? Cache.MeshSpaceRefRotations[ParentIdx] : FQuat::Identity;
				Cache.MeshSpaceRefRotations[i] = ParentMeshRot * RefBonePose[i].GetRotation();
				Cache.MeshSpaceRefRotations[i].Normalize();
			}

			// Pre-compute corrective rotations: MirrorQuat(SourceMeshRot).Inverse() * TargetMeshRot
			Cache.MeshSpaceRefRotationCorrections.Init(FQuat::Identity, NumBones);
			for (int32 i = 1; i < NumBones; ++i)
			{
				const int32 MirroredIdx = Cache.SkeletonBoneIndexToMirroredMap[i];
				if (MirroredIdx == INDEX_NONE) continue;

				Cache.MeshSpaceRefRotationCorrections[i] = FAnimationRuntime::MirrorQuat(Cache.MeshSpaceRefRotations[i], MirrorDataTable->MirrorAxis).Inverse() * Cache.MeshSpaceRefRotations[MirroredIdx];
				Cache.MeshSpaceRefRotationCorrections[i].Normalize();
			}
		}
		
		// Build curve mirror pairs whatever the channel flags are, for the same reason as the ref rotations.
		{
			Cache.MirrorCurvePairs.Reset();

			// Build curve mirror pairs (deduplicated - each bidirectional pair stored once).
			// Self-mirrors (Name == MirroredName) are excluded; swapping a float with itself is a no-op.
			TSet<FName> AddedCurves;
			MirrorDataTable->ForeachRow<FMirrorTableRow>(TEXT("UE::UAF::FUAFMirrorAnimOp::EnsureCache::Curves"), [&](const FName& Key, const FMirrorTableRow& Value)
			{
				const bool bIsCurve = Value.MirrorEntryType == EMirrorRowType::Curve;
				const bool bIsSelfMirror = Value.Name == Value.MirroredName;
				const bool bIsAlreadyAdded = AddedCurves.Contains(Value.Name) || AddedCurves.Contains(Value.MirroredName);
					
				if (Value.bEnabled && bIsCurve && !bIsSelfMirror && !bIsAlreadyAdded)
				{
					Cache.MirrorCurvePairs.Add({ Value.Name, Value.MirroredName });
					AddedCurves.Add(Value.Name);
					AddedCurves.Add(Value.MirroredName);
				}
			});
		}

		Cache.CachedSkeletalMesh = SkeletalMesh;
		Cache.CachedMirrorTable = MirrorDataTable;
		Cache.CachedSkeletonGuid = SkeletonGuid;
		Cache.CachedVirtualBoneGuid = VirtualBoneGuid;
	}

	void FUAFMirrorAnimOp::MirrorBones(FPoseValueBundle& Pose, const USkeleton* Skeleton)
	{
		TBoundValueMap<FBoneTransformAnimationAttribute>* BoneMap = Pose.FindBoneTransforms();
		if (!BoneMap)
		{
			return;
		}

		const FTypedSetSchema& BoneTypedSet = BoneMap->GetTypedSet();

		const FReferenceSkeleton& RefSkel = Skeleton->GetReferenceSkeleton();
		const int32 NumSetBones = BoneTypedSet.Num();
		const EAxis::Type MirrorAxis = MirrorDataTable->MirrorAxis;
		
		// Mirrors a local-space transform from source bone to target bone.
		// Ported from the MirrorTransform lambda in UAF::MirrorPose (Mirroring.cpp).
		const auto MirrorTransform = [&](
			const FTransform& SourceTransform,
			const int32       SourceParentSkelIdx,
			const int32       SourceSkelIdx,
			const int32       TargetParentSkelIdx) -> FTransform
		{
			const FQuat TargetParentRefRot = (TargetParentSkelIdx >= 0) ? Cache.MeshSpaceRefRotations[TargetParentSkelIdx] : FQuat::Identity;
			const FQuat SourceParentRefRot = (SourceParentSkelIdx >= 0) ? Cache.MeshSpaceRefRotations[SourceParentSkelIdx] : FQuat::Identity;

			// Translation: local → mesh space → reflect → target parent local space
			FVector T = SourceTransform.GetTranslation();
			T = SourceParentRefRot.RotateVector(T);
			T = FAnimationRuntime::MirrorVector(T, MirrorAxis);
			T = TargetParentRefRot.UnrotateVector(T);

			// Rotation: local → mesh space → reflect → corrective align → target parent local space
			FQuat Q = SourceTransform.GetRotation();
			Q = SourceParentRefRot * Q;
			Q = FAnimationRuntime::MirrorQuat(Q, MirrorAxis);
			Q *= Cache.MeshSpaceRefRotationCorrections[SourceSkelIdx];
			Q = TargetParentRefRot.Inverse() * Q;
			Q.Normalize();

			// Scale is not affected by mirroring
			return FTransform(Q, T, SourceTransform.GetScale3D());
		};

		for (int32 SetIndex = 0; SetIndex < NumSetBones; ++SetIndex)
		{
			const FAttributeSetIndex ASetIdx(SetIndex);
			const int32 SkelIdx = BoneTypedSet.GetBindingIndex(ASetIdx).GetSkeletonBoneIndex().GetInt();

			if (!Cache.SkeletonBoneIndexToMirroredMap.IsValidIndex(SkelIdx))
			{
				continue;
			}
			
			const int32 MirroredSkelIdx = Cache.SkeletonBoneIndexToMirroredMap[SkelIdx];
			if (MirroredSkelIdx == INDEX_NONE)
			{
				continue; // bone has no mirror counterpart
			}

			const FAttributeSetIndex MirroredASetIdx = BoneTypedSet.GetIndex(FAttributeBindingIndex(FSkeletonPoseBoneIndex(MirroredSkelIdx)));
			if (!MirroredASetIdx.IsValid())
			{
				continue; // mirror not in this LOD's typed set
			}

			// For non-self pairs, process only when this bone is the smaller index to avoid double-processing
			const bool bIsSelfMirror = (SkelIdx == MirroredSkelIdx);
			if (!bIsSelfMirror && MirroredSkelIdx < SkelIdx)
			{
				continue;
			}

			const int32 ParentSkelIdx = RefSkel.GetParentIndex(SkelIdx);
			const int32 MirroredParentSkelIdx  = RefSkel.GetParentIndex(MirroredSkelIdx);

			if (bIsSelfMirror)
			{
				const FTransform MirroredTransform = MirrorTransform(BoneMap->GetValue(ASetIdx).Value, ParentSkelIdx, SkelIdx, ParentSkelIdx);
				BoneMap->SetValue(ASetIdx, FBoneTransformAnimationAttribute{ MirroredTransform });
			}
			else
			{
				const FTransform OriginalAtBone = BoneMap->GetValue(ASetIdx).Value;
				const FTransform OriginalAtMirror = BoneMap->GetValue(MirroredASetIdx).Value;

				const FTransform MirroredAtBone = MirrorTransform(OriginalAtBone, ParentSkelIdx, SkelIdx, MirroredParentSkelIdx);
				const FTransform MirroredAtMirror = MirrorTransform(OriginalAtMirror, MirroredParentSkelIdx, MirroredSkelIdx, ParentSkelIdx);

				BoneMap->SetValue(ASetIdx, FBoneTransformAnimationAttribute{ MirroredAtMirror });
				BoneMap->SetValue(MirroredASetIdx, FBoneTransformAnimationAttribute{ MirroredAtBone });
			}
		}
	}

	void FUAFMirrorAnimOp::MirrorCurves(FPoseValueBundle& Pose)
	{
		TBoundValueMap<FFloatAnimationAttribute>* FloatMap = Pose.FindFloatCurves();
		if (!FloatMap)
		{
			return;
		}

		const FTypedSetSchema& TypedSet = FloatMap->GetTypedSet();

		for (const TPair<FName, FName>& Pair : Cache.MirrorCurvePairs)
		{
			const FAttributeSetIndex SrcIdx = TypedSet.FindIndex(Pair.Key);
			const FAttributeSetIndex DstIdx = TypedSet.FindIndex(Pair.Value);

			if (SrcIdx.IsValid() && DstIdx.IsValid())
			{
				const FFloatAnimationAttribute SrcFloat = FloatMap->GetValue(SrcIdx);
				const FFloatAnimationAttribute DstFloat = FloatMap->GetValue(DstIdx);
				FloatMap->SetValue(DstIdx, SrcFloat);
				FloatMap->SetValue(SrcIdx, DstFloat);
			}
		}
	}

	namespace Private
	{
		// A transform relative to the root, not a local-space bone transform, so mirroring it is a simple axis reflection
		static FTransform MirrorRootRelativeTransform(const FTransform& Transform, EAxis::Type MirrorAxis)
		{
			FTransform Mirrored = Transform;
			Mirrored.SetTranslation(FAnimationRuntime::MirrorVector(Transform.GetTranslation(), MirrorAxis));
			Mirrored.SetRotation(FAnimationRuntime::MirrorQuat(Transform.GetRotation(), MirrorAxis));
			return Mirrored;
		}
	}

	void FUAFMirrorAnimOp::MirrorAttributes(FPoseValueBundle& Pose, const USkeleton* Skeleton) const
	{
		const EAxis::Type MirrorAxis = MirrorDataTable->MirrorAxis;

		// The root motion and bone results of the pose attribute requests made above this op are relative to the current root,
		// like root motion, and are mirrored with the attributes. A bone sample keeps its name, so after this it is where
		// the counterpart of that bone is.
		// Only those results are touched. The map is shared, and what else is in it is not known to be in a space that mirrors.
		TUnboundValueMap<FTransformAnimationAttribute>* UnboundTransforms = Pose.GetUnboundValueMaps().Find<FTransformAnimationAttribute>();
		if (UnboundTransforms != nullptr && PoseAttributeRequestsView != nullptr)
		{
			for (int32 RequestIndex = 0; RequestIndex < PoseAttributeRequestsView->Num(); ++RequestIndex)
			{
				const FInstancedStruct& Request = PoseAttributeRequestsView->GetRequest(RequestIndex);
				const UScriptStruct* RequestType = Request.GetScriptStruct();
				if (RequestType == nullptr
					|| !(RequestType->IsChildOf(FUAFRootMotionDeltaRequest::StaticStruct()) || RequestType->IsChildOf(FUAFBoneAttributeRequest::StaticStruct())))
				{
					continue;
				}

				if (FTransformAnimationAttribute* Result = UnboundTransforms->Find(Request.Get<FUAFPoseAttributeRequest>().RequestName))
				{
					Result->Value = Private::MirrorRootRelativeTransform(Result->Value, MirrorAxis);
				}
			}
		}

		const FTypedSetSchema* TransformTypedSet = Pose.GetNamedSet().FindTypedSet<FTransformAnimationAttribute>();
		if (TransformTypedSet == nullptr)
		{
			return;
		}

		const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>();
		TBoundValueMap<FTransformAnimationAttribute>* TransformMap = Pose.GetBoundValueMaps().Find<FTransformAnimationAttribute>(MappingKey);
		if (!TransformMap)
		{
			return;
		}

		// Root motion is a component-space delta
		const FAttributeSetIndex RootMotionIdx = TransformTypedSet->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName);
		if (RootMotionIdx.IsValid())
		{
			const FTransform RootMotion = Private::MirrorRootRelativeTransform(TransformMap->GetValue(RootMotionIdx).Value, MirrorAxis);
			TransformMap->SetValue(RootMotionIdx, FTransformAnimationAttribute{ RootMotion });
		}
	}
}
