// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperPreviewEvaluator.h"

#include "Animation/AnimCurveTypes.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "RigMapperDefinition.h"
#include "RigMapperEditorLog.h"

FString FRigMapperPreviewStats::ToString() const
{
	if (bEvaluationFailed)
	{
		return TEXT("Evaluation failed. See Output Log.");
	}

	if (DefinitionInputCount == 0)
	{
		return TEXT("Definition has no inputs.");
	}

	// SourceCurveCount is omitted from both messages. On a RigLogic rig it is dominated by that graph's
	// own output curves, which can never be definition inputs, making it a misleading denominator.
	if (MatchedInputCount == 0)
	{
		return FString::Printf(
			TEXT("0/%d inputs matched. Is a source animation playing?"),
			DefinitionInputCount);
	}

	return FString::Printf(
		TEXT("%d/%d inputs matched, %d outputs written."),
		MatchedInputCount,
		DefinitionInputCount,
		WrittenOutputCount);
}

void FRigMapperPreviewEvaluator::SetDefinition(URigMapperDefinition* InDefinition)
{
	Definition = InDefinition;
	Invalidate();
}

void FRigMapperPreviewEvaluator::Invalidate()
{
	Processor = FRigMapperProcessor();
	bProcessorBuilt = false;

	CachedInputNames.Reset();
	CachedOutputNames.Reset();
	LastOutputCurves.Reset();
	LastStats = FRigMapperPreviewStats();

	// AppliedCurveNames is not reset here. It tracks overrides living on the target component; clearing
	// it would lose the ability to retire them. Use ClearTargetOverrides to remove them.
}

bool FRigMapperPreviewEvaluator::EnsureProcessor()
{
	if (bProcessorBuilt)
	{
		return Processor.IsValid();
	}

	URigMapperDefinition* DefinitionPtr = Definition.Get();
	if (!DefinitionPtr)
	{
		return false;
	}

	// The definitions singleton is keyed by asset path, so a definition edited in place would otherwise
	// return the rig mapper compiled from its previous contents.
	FRigMapperDefinitionsSingleton::Get().ClearFromCache(DefinitionPtr);

	Processor = FRigMapperProcessor(DefinitionPtr);
	bProcessorBuilt = true;

	if (!Processor.IsValid())
	{
		return false;
	}

	// Snapshot once and reuse; the processor caches its index mapping against the exact input list given.
	CachedInputNames = Processor.GetInputNames();
	CachedOutputNames = Processor.GetOutputNames();

	return true;
}

bool FRigMapperPreviewEvaluator::IsReadyToEvaluate() const
{
	return bProcessorBuilt && Processor.IsValid();
}

bool FRigMapperPreviewEvaluator::EvaluatePose(const TMap<FName, float>& InSourceCurves, TMap<FName, float>& OutTargetCurves)
{
	OutTargetCurves.Reset();

	LastStats = FRigMapperPreviewStats();
	LastStats.SourceCurveCount = InSourceCurves.Num();
	LastOutputCurves.Reset();

	if (!EnsureProcessor())
	{
		LastStats.bEvaluationFailed = true;
		return false;
	}

	LastStats.DefinitionInputCount = CachedInputNames.Num();

	// Packed in CachedInputNames order. An input with no source curve is left unset, not zeroed, so
	// downstream features fall back to their own defaults.
	FRigMapperProcessor::FPoseValues InputValues;
	InputValues.Reserve(CachedInputNames.Num());

	for (const FName& InputName : CachedInputNames)
	{
		if (const float* SourceValue = InSourceCurves.Find(InputName))
		{
			InputValues.Add(*SourceValue);
			++LastStats.MatchedInputCount;
		}
		else
		{
			InputValues.Add(TOptional<float>());
		}
	}

	FRigMapperProcessor::FPoseValues OutputValues;
	if (!Processor.EvaluateFrame(CachedInputNames, InputValues, OutputValues))
	{
		LastStats.bEvaluationFailed = true;
		return false;
	}

	for (int32 OutputIndex = 0; OutputIndex < CachedOutputNames.Num() && OutputIndex < OutputValues.Num(); OutputIndex++)
	{
		// An unset output means no feature produced a value for it, so it is omitted rather than zeroed.
		if (OutputValues[OutputIndex].IsSet())
		{
			OutTargetCurves.Add(CachedOutputNames[OutputIndex], OutputValues[OutputIndex].GetValue());
		}
	}

	LastStats.WrittenOutputCount = OutTargetCurves.Num();
	LastOutputCurves = OutTargetCurves;

	return true;
}

bool FRigMapperPreviewEvaluator::ApplyToTarget(const USkeletalMeshComponent* InSourceComponent, USkeletalMeshComponent* InTargetComponent)
{
	if (!InSourceComponent || !InTargetComponent)
	{
		return false;
	}

	// Read the source's evaluated pose rather than sampling an AnimSequence, so retargeting, additives
	// and blending are already accounted for.
	TMap<FName, float> SourceCurves;
	InSourceComponent->GetAnimationCurves().ForEachElement(
		[&SourceCurves](const UE::Anim::FCurveElement& InElement)
		{
			SourceCurves.Add(InElement.Name, InElement.Value);
		});

	return ApplyCurvesToTarget(SourceCurves, InTargetComponent);
}

bool FRigMapperPreviewEvaluator::ApplyCurvesToTarget(const TMap<FName, float>& InSourceCurves, USkeletalMeshComponent* InTargetComponent)
{
	if (!InTargetComponent)
	{
		return false;
	}

	TMap<FName, float> TargetCurves;
	const bool bEvaluated = EvaluatePose(InSourceCurves, TargetCurves);

	// A failed evaluation drives nothing, but must still fall through to the retirement sweep below so
	// the previous result is not left on the target.
	if (!bEvaluated)
	{
		TargetCurves.Reset();
	}

	UAnimSingleNodeInstance* TargetAnimInstance = Cast<UAnimSingleNodeInstance>(InTargetComponent->GetAnimInstance());
	if (!TargetAnimInstance)
	{
		UE_LOGF(
			LogRigMapperEditor,
			Verbose,
			"Preview target has no UAnimSingleNodeInstance; %d output curves were evaluated but not applied.",
			TargetCurves.Num())
		return false;
	}

	/**
	 * Retire names this evaluation no longer drives, before writing the new ones.
	 *
	 * Sweeps both the tracked set and every output the definition can produce, so a desynced
	 * AppliedCurveNames cannot leave a curve stuck.
	 *
	 * Retirement writes 0.0 with bRemoveIfZero=false; it must never remove the override. Removing it
	 * drops the curve from the pose, and FAnimNode_RigLogic's cached control path only writes controls
	 * that have a curve present, so the control keeps its last value indefinitely.
	 *
	 * Zero is the correct neutral only while the target plays no animation of its own.
	 */
	for (const FName& PreviouslyApplied : AppliedCurveNames)
	{
		if (!TargetCurves.Contains(PreviouslyApplied))
		{
			TargetAnimInstance->SetPreviewCurveOverride(PreviouslyApplied, 0.0f, false);
		}
	}

	for (const FName& PossibleOutput : CachedOutputNames)
	{
		if (!TargetCurves.Contains(PossibleOutput))
		{
			TargetAnimInstance->SetPreviewCurveOverride(PossibleOutput, 0.0f, false);
		}
	}

	AppliedCurveNames.Reset();

	for (const TPair<FName, float>& TargetCurve : TargetCurves)
	{
		// bRemoveIfZero=false: a curve driven deliberately to zero must keep overriding, otherwise the
		// target falls back to its own animation for the controls the definition is holding closed.
		TargetAnimInstance->SetPreviewCurveOverride(TargetCurve.Key, TargetCurve.Value, false);
		AppliedCurveNames.Add(TargetCurve.Key);
	}

	// Reports whether the mapping ran, not whether the target changed; a false return can mean
	// "cleared everything". The caller must re-pose the target either way.
	return bEvaluated;
}

void FRigMapperPreviewEvaluator::ClearTargetOverrides(USkeletalMeshComponent* InTargetComponent)
{
	if (!InTargetComponent)
	{
		AppliedCurveNames.Reset();
		return;
	}

	if (UAnimSingleNodeInstance* TargetAnimInstance = Cast<UAnimSingleNodeInstance>(InTargetComponent->GetAnimInstance()))
	{
		// Persistent zeros, not removals - see the retirement sweep in ApplyCurvesToTarget.
		for (const FName& AppliedName : AppliedCurveNames)
		{
			TargetAnimInstance->SetPreviewCurveOverride(AppliedName, 0.0f, false);
		}

		// Also sweeps the definition's whole output set, so anything the tracked set missed is released.
		for (const FName& PossibleOutput : CachedOutputNames)
		{
			TargetAnimInstance->SetPreviewCurveOverride(PossibleOutput, 0.0f, false);
		}
	}

	AppliedCurveNames.Reset();
}
