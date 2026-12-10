// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFUseExternalPoseAnimOp.h"

#include "CoreGlobals.h"
#include "Engine/SkeletalMesh.h"
#include "EngineLogs.h"
#include "Graph/AnimNext_LODPose.h"
#include "RemapPoseDataPool.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/ValueRuntime/InteropUtils.h"
#include "UAF/ValueRuntime/PoseValueBundleSnapshot.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFUseExternalPoseAnimOp)

namespace UE::UAF
{

void FUAFUseExternalPoseAnimOp::ConvertLODPoseToValueBundle(
	const FAnimNextGraphLODPose& InputPose,
	const TReferencePose<FDefaultAllocator, FDefaultSetAllocator>* TargetRefPose,
	FPoseValueBundleStack& OutValueBundle)
{
	const FLODPoseHeap& SourcePose = InputPose.LODPose;
	checkf(!SourcePose.IsMeshSpaceAdditive(), TEXT("Use External Pose: Expected local-space input, but received a mesh-space additive LOD pose."));
	const FReferencePose* SourceRefPose = SourcePose.RefPose;

	// Determine if we need to remap between different skeletons
	const bool bNeedsRemap = SourceRefPose != nullptr && TargetRefPose != nullptr
		&& FRemapPoseDataPool::NeedsRemapping(*SourceRefPose, *TargetRefPose);

	const FLODPoseHeap* PoseToConvert = &SourcePose;
	FLODPoseHeap RemappedPose;

	if (bNeedsRemap)
	{
		const FRemapPoseData& RemapData = FRemapPoseDataPool::Get().GetRemapData(*SourceRefPose, *TargetRefPose);
		RemapData.RemapPose(SourcePose, RemappedPose);
		PoseToConvert = &RemappedPose;
	}

	OutValueBundle.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local, SourcePose.IsAdditive()));
	FPoseValueBundle& Pose = FPoseValueBundle::From(OutValueBundle);

	ConvertBones(*PoseToConvert, Pose);
	ConvertCurves(InputPose.Curves, Pose);
}

FUAFUseExternalPoseAnimOp::FUAFUseExternalPoseAnimOp()
	: FUAFAnimOp(0, 1)
{
	InitializeAs<FUAFUseExternalPoseAnimOp>();
}

bool FUAFUseExternalPoseAnimOp::CanRemapTo(const USkeletalMesh* TargetMesh) const
{
	if (TargetMesh == nullptr || CachedLODPose == nullptr || !CachedLODPose->LODPose.IsValid())
	{
		return false;
	}

	if (TargetRefPose != nullptr)
	{
		return TargetRefPose->SkeletalMesh.Get() == TargetMesh;
	}

	// Without a target reference pose, only the same mesh has a known local frame.
	const FReferencePose* SourceRefPose = CachedLODPose->LODPose.RefPose;
	return SourceRefPose != nullptr && SourceRefPose->SkeletalMesh.Get() == TargetMesh;
}

void FUAFUseExternalPoseAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
{
	const FNamedSetSchema& NamedSet = Evaluator.GetActiveEvaluationContext().GetNamedSet();

	// Snapshots have no source reference pose for retargeting. Only reuse the exact target set.
	if (CachedPoseSnapshot != nullptr)
	{
		const FPoseValueBundle* CapturedPose = CachedPoseSnapshot->GetPose(NamedSet.GetAttributeSchema());
		if (CapturedPose != nullptr && !CapturedPose->IsEmpty() && &CapturedPose->GetNamedSet() == &NamedSet)
		{
			Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeImmutable(CapturedPose));
			return;
		}
	}

	if (CachedLODPose && CachedLODPose->LODPose.IsValid())
	{
		if (bPreserveSourcePose && SourceNamedSet != nullptr)
		{
			checkf(!CachedLODPose->LODPose.IsMeshSpaceAdditive(), TEXT("Use External Pose: Expected local-space input, but received a mesh-space additive LOD pose."));
			// Borrow schema defaults while the method reads or converts the original source pose.
			Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeImmutable(&SourceNamedSet->GetDefaultAttributeValues()));
			return;
		}

		if (!bPreserveSourcePose && CanRemapTo(Evaluator.GetActiveEvaluationContext().GetSkeletalMesh()))
		{
			FPoseValueBundleStack OutValueBundle(NamedSet);
			ConvertLODPoseToValueBundle(*CachedLODPose, TargetRefPose, OutValueBundle);
			Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(OutValueBundle)));
			return;
		}
	}

	// Fallback, push an empty bundle (reference pose)
	FPoseValueBundleStack EmptyBundle(NamedSet);
	Evaluator.GetEvaluationStack().Push(FPoseValueBundleCoWRef::MakeFrom(MoveTemp(EmptyBundle)));
}

FUAFRemapExternalPoseAnimOp::FUAFRemapExternalPoseAnimOp()
	: FUAFAnimOp(1, 1)
{
	InitializeAs<FUAFRemapExternalPoseAnimOp>();
}

void FUAFRemapExternalPoseAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
{
	if (Evaluator.GetEvaluationStack().IsEmpty())
	{
		return;
	}
	FPoseValueBundleCoWRef* InputRef = Evaluator.GetEvaluationStack().PeekMutable();

	const FAnimNextGraphLODPose* const InputPose = InputOp != nullptr ? InputOp->CachedLODPose : nullptr;
	const FNamedSetSchema& TargetSet = Evaluator.GetActiveEvaluationContext().GetNamedSet();
	const bool bMissingSourceSchema = InputOp != nullptr && InputOp->bPreserveSourcePose
		&& InputPose != nullptr && InputOp->SourceNamedSet == nullptr;
	const bool bUnconsumedSource = InputOp != nullptr && InputOp->bPreserveSourcePose
		&& InputOp->SourceNamedSet != nullptr
		&& InputPose != nullptr && InputPose->LODPose.IsValid()
		&& &InputRef->Get() == &InputOp->SourceNamedSet->GetDefaultAttributeValues();
	if (&InputRef->Get().GetNamedSet() == &TargetSet && !bMissingSourceSchema && !bUnconsumedSource)
	{
		return;
	}

	FPoseValueBundleStack OutputBundle(TargetSet);
	const USkeletalMesh* TargetMesh = Evaluator.GetActiveEvaluationContext().GetSkeletalMesh();
	if (bUnconsumedSource && &InputRef->Get().GetNamedSet() == &TargetSet)
	{
		// The source already uses the target set. Restore its animation without remapping.
		FUAFUseExternalPoseAnimOp::ConvertLODPoseToValueBundle(*InputPose, nullptr, OutputBundle);
	}
	else if (InputPose != nullptr && InputOp->CanRemapTo(TargetMesh))
	{
		// Failed methods leave the source untouched. Reuse the original remap.
		FUAFUseExternalPoseAnimOp::ConvertLODPoseToValueBundle(*InputPose, InputOp->TargetRefPose, OutputBundle);
	}
	else
	{
		UE_CALL_ONCE([]
		{
			UE_LOGF(LogAnimation, Warning, "Use External Pose: Cannot remap a foreign bundle without a source reference pose. Using the target reference pose.");
		});
	}

	*InputRef = FPoseValueBundleCoWRef::MakeFrom(MoveTemp(OutputBundle));
}

} // namespace UE::UAF
