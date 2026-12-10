// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RetargetEditor/IKRetargetFrameEvaluator.h"

#include "Animation/AnimSequence.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetOverrides.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Retargeter/IKRetargetProfile.h"
#include "Retargeter/RetargetOps/SpeedPlantingOp.h"

namespace UE::IKRigEditor::Private
{
	FRetargetFrameEvaluator::FRetargetFrameEvaluator(FIKRetargetProcessor& InProcessor, const UIKRetargeter& InRetargeter, const TArray<FName>& InOverrideSetNames)
		: Processor(InProcessor)
		, Retargeter(InRetargeter)
		, OverrideSetNames(InOverrideSetNames)
	{
		SourceComponentPose.SetNum(Processor.GetSkeleton(ERetargetSourceOrTarget::Source).BoneNames.Num());

		// get list of all speed curves referenced by the speed planting ops (if there are any)
		const TArray<FIKRetargetSpeedPlantingOp*> SpeedPlantingOps = const_cast<UIKRetargeter&>(Retargeter).GetAllRetargetOpsOfType<FIKRetargetSpeedPlantingOp>();
		for (FIKRetargetSpeedPlantingOp* SpeedPlantingOp : SpeedPlantingOps)
		{
			SpeedCurveNames.Append(SpeedPlantingOp->GetRequiredSpeedCurves());
		}

		// build a list of all curve names that are bound to override set properties
		// this mirrors FAnimNode_RetargetPoseFromMesh::CopyBoundCurveValues() for the offline path
		for (const TTuple<FName, FRetargetOverrideSet>& OverrideSet : Retargeter.GetOverrideSets())
		{
			for (const FRetargetOpOverrides& OpOverrides : OverrideSet.Value.OpOverrides)
			{
				for (const FRetargetOpPropertyOverride& PropertyOverride : OpOverrides.PropertyOverrides)
				{
					const FName BoundCurveName = PropertyOverride.GetBoundCurveName();
					if (!BoundCurveName.IsNone())
					{
						BoundCurveNames.AddUnique(BoundCurveName);
					}
				}
			}
		}
	}

	void FRetargetFrameEvaluator::BeginSequence(UAnimSequence& InSequence)
	{
		Sequence = &InSequence;

		// ensure we evaluate the source animation using the skeletal mesh proportions that were evaluated in the viewport
		EvaluationOptions = FAnimPoseEvaluationOptions();
		EvaluationOptions.OptionalSkeletalMesh = const_cast<USkeletalMesh*>(Processor.GetSkeleton(ERetargetSourceOrTarget::Source).SkeletalMesh);
		// ensure WYSIWYG with editor by ensuring the same root motion is applied to the pose, not to the component
		EvaluationOptions.bExtractRootMotion = false;
		EvaluationOptions.bIncorporateRootMotionIntoPose = true;

		// reset playback of ops
		Processor.OnPlaybackReset();
	}

	const TArray<FTransform>& FRetargetFrameEvaluator::EvaluateFrame(const int32 InFrameIndex)
	{
		check(Sequence);

		// get the source global pose
		FAnimPose SourcePoseAtFrame;
		UAnimPoseExtensions::GetAnimPoseAtFrame(Sequence, InFrameIndex, EvaluationOptions, SourcePoseAtFrame);

		// we don't use UAnimPoseExtensions::GetBoneNames as the sequence can store bones that only exist on the
		// skeleton, but not on the current mesh. This results in indices discrepancy
		const TArray<FName>& SourceBoneNames = Processor.GetSkeleton(ERetargetSourceOrTarget::Source).BoneNames;
		for (int32 BoneIndex = 0; BoneIndex < SourceBoneNames.Num(); BoneIndex++)
		{
			SourceComponentPose[BoneIndex] = UAnimPoseExtensions::GetBonePose(SourcePoseAtFrame, SourceBoneNames[BoneIndex], EAnimPoseSpaces::World);
		}

		// strip all scale out of the pose values, the translation of a component-space pose has incorporated scale values
		for (FTransform& Transform : SourceComponentPose)
		{
			Transform.SetScale3D(FVector::OneVector);
		}

		// calculate the delta time
		const float TimeAtCurrentFrame = Sequence->GetTimeAtFrame(InFrameIndex);
		float DeltaTime = TimeAtCurrentFrame;
		if (InFrameIndex > 0)
		{
			const float TimeAtPrevFrame = Sequence->GetTimeAtFrame(InFrameIndex-1);
			DeltaTime = TimeAtCurrentFrame - TimeAtPrevFrame;
		}

		// record the speed curves (for speed-based IK planting) that are missing from the sequence
		constexpr bool bForceUseRawData = false;
		for (const FName& SpeedCurveName : SpeedCurveNames)
		{
			if (!Sequence->HasCurveData(SpeedCurveName, bForceUseRawData))
			{
				TSet<FName>& MissingCurves = MissingSpeedCurves.FindOrAdd(Sequence->GetName());
				MissingCurves.Add(SpeedCurveName);
			}
		}

		// sample curve-bound override values from the source sequence at the current frame time
		// a curve missing from the sequence is left out of the map, not set to zero: the override manager then applies the override's
		// stored value instead (see FIKRetargetRuntimeOverrideManager::ApplyPropertyOverridesToOps), the same as the anim node
		BoundCurveValues.Reset();
		for (const FName& BoundCurveName : BoundCurveNames)
		{
			if (Sequence->HasCurveData(BoundCurveName, bForceUseRawData))
			{
				BoundCurveValues.Add(BoundCurveName, Sequence->EvaluateCurveData(BoundCurveName, FAnimExtractContext(static_cast<double>(TimeAtCurrentFrame))));
			}
		}

		// let the retargeter scale the input pose, then let ops sample data directly from anim sequence
		Processor.ApplySourceScaleToPose(SourceComponentPose);
		Processor.UpdateOpsFromAnimSequence(Sequence, TimeAtCurrentFrame);

		return Run(DeltaTime);
	}

	const TArray<FTransform>& FRetargetFrameEvaluator::EvaluatePose(const TArray<FTransform>& InSourceComponentPose)
	{
		check(InSourceComponentPose.Num() == SourceComponentPose.Num());
		SourceComponentPose = InSourceComponentPose;

		// strip all scale out of the pose values, the translation of a component-space pose has incorporated scale values
		for (FTransform& Transform : SourceComponentPose)
		{
			Transform.SetScale3D(FVector::OneVector);
		}

		// a single pose has no curves to drive overrides, so they apply their default values
		BoundCurveValues.Reset();
		Processor.ApplySourceScaleToPose(SourceComponentPose);
		return Run(0.0f);
	}

	const TArray<FTransform>& FRetargetFrameEvaluator::Run(const float InDeltaTime)
	{
		// get the settings profile
		FRetargetProfile SettingsProfile;
		SettingsProfile.FillProfileWithAssetSettings(&Retargeter);

		// run the retargeter
		FRetargetRunParameters Params;
		Params.SourceGlobalPose = &SourceComponentPose;
		Params.Profile = &SettingsProfile;
		Params.OverrideSetsToApply = OverrideSetNames;
		Params.BoundCurveValues = BoundCurveNames.IsEmpty() ? nullptr : &BoundCurveValues;
		Params.DeltaTime = InDeltaTime;
		return Processor.RunRetargeter(Params);
	}
}
