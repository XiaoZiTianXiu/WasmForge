// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimOps/UAFTranslationRetargetAnimOp.h"

#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "Graph/AnimNext_LODPose.h"
#include "UAF/ValueRuntime/InteropUtils.h"

namespace UE::UAF
{
	// Preserve source attribute defaults and curve precedence without allocating source bone values.
	static void CopySourceNonBoneValues(const FAnimNextGraphLODPose& SourcePose, const FNamedSetSchema& SourceSet, FPoseValueBundle& OutPose)
	{
		FPoseValueBundleStack Values(SourceSet);
		const bool bAdditive = SourcePose.LODPose.IsAdditive();
		Values.SetValueSpace(FValueSpace(EValueSpaceType::Local, bAdditive));
		FBoundMapCollection& BoundMaps = Values.GetBoundValueMaps();
		if (bAdditive)
		{
			for (auto It = SourceSet.CreateTypedSetIterator(); It; ++It)
			{
				const FTypedSetSchema& TypedSet = *It;
				if (TypedSet.GetType() != FBoneTransformAnimationAttribute::StaticStruct())
				{
					BoundMaps.Add(FAttributeMappingKey::MakeFromTo(TypedSet.GetType()))->FillWithIdentity(true);
				}
			}
		}
		else
		{
			const FPoseValueBundle& Defaults = SourceSet.GetDefaultAttributeValues();
			for (auto It = Defaults.GetBoundValueMaps().CreateConstIterator(); It; ++It)
			{
				if (It.GetAttributeType() != FBoneTransformAnimationAttribute::StaticStruct())
				{
					BoundMaps.Append(It.GetMap()->Duplicate(Values.GetAllocator()));
				}
			}
			Values.GetUnboundValueMaps() = Defaults.GetUnboundValueMaps();
		}
		ConvertCurves(SourcePose.Curves, Values);
		CopyNonBoneValues(Values, OutPose);
	}

	FUAFTranslationRetargetAnimOp::FUAFTranslationRetargetAnimOp()
	{
		InitializeAs<FUAFTranslationRetargetAnimOp>();
	}

	void FUAFTranslationRetargetAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
	{
		SCOPED_NAMED_EVENT(AnimOp_TranslationRetarget, FColor::Green);

		if (SourcePose == nullptr || !SourcePose->LODPose.IsValid() || SourcePose->LODPose.IsMeshSpaceAdditive())
		{
			return;
		}
		const FReferencePose* SourceRefPose = SourcePose->LODPose.RefPose;

		FPoseValueBundleCoWRef* InputRef = Evaluator.GetEvaluationStack().PeekMutable();
		if (InputRef->Get().IsEmpty())
		{
			return;
		}

		const FUAFAnimOpValueEvaluationContext& Context = Evaluator.GetActiveEvaluationContext();
		const FNamedSetSchema& TargetNamedSet = Context.GetNamedSet();
		const FReferencePose* EffectiveTargetRefPose = TargetRefPose;
		if (EffectiveTargetRefPose == nullptr && Context.GetSkeletalMesh() != nullptr
			&& SourceRefPose->SkeletalMesh.Get() == Context.GetSkeletalMesh())
		{
			EffectiveTargetRefPose = SourceRefPose;
		}
		if (EffectiveTargetRefPose == nullptr || EffectiveTargetRefPose->SkeletalMesh.Get() != Context.GetSkeletalMesh())
		{
			return;
		}

		if (!RetargetData.IsBuiltFor(*SourceRefPose, TargetNamedSet))
		{
			FPoseValueBundleRetargetingTools::BuildRetargetData(*SourceRefPose, TargetNamedSet, RetargetData);
		}

		FPoseValueBundleStack Output(TargetNamedSet);
		Output.InitPoseWithValueSpace(FValueSpace(EValueSpaceType::Local, SourcePose->LODPose.IsAdditive()));
		if (FPoseValueBundleRetargetingTools::RetargetTranslation(RetargetData, *SourcePose, *EffectiveTargetRefPose, Output))
		{
			const FPoseValueBundle& Input = InputRef->Get();
			if (&Input == &Input.GetNamedSet().GetDefaultAttributeValues())
			{
				CopySourceNonBoneValues(*SourcePose, Input.GetNamedSet(), Output);
			}
			else
			{
				CopyNonBoneValues(Input, Output);
			}
			*InputRef = FPoseValueBundleCoWRef::MakeFrom(MoveTemp(Output));
		}
	}

	TUniquePtr<FUAFRetargetAnimOp> FUAFTranslationRetargetMethodDesc::CreateOp() const
	{
		return MakeUnique<FUAFTranslationRetargetAnimOp>();
	}
} // namespace UE::UAF
