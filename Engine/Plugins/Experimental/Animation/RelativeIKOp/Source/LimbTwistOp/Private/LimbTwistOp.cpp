// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LimbTwistOp.h"

#include "Retargeter/IKRetargetOpUtils.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Rig/IKRigDefinition.h"

#if WITH_EDITOR
#include "PrimitiveDrawInterface.h"
#include "PrimitiveDrawingUtils.h"
#include "Engine/EngineTypes.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(LimbTwistOp)

#define LOCTEXT_NAMESPACE "LimbTwistOp"

// ------------------------------------------------------------------------------------------------
// FTwistChainHandler
// ------------------------------------------------------------------------------------------------

namespace
{
	/** Find the index of a query-chain bone's equivalent in another chain.
	 * 1:1 mapping when both chains have the same bone count; closest-parametric otherwise.
	 * TODO: replace with FResolvedBoneChain::GetEquivalentBoneInOtherChain once that helper is
	 * exported from IKRig or this op moves into the IKRig module wholesale. */
	int32 FindEquivalentChainIndex(
		const FResolvedBoneChain& InQueryChain,
		const int32 InQueryIndex,
		const FResolvedBoneChain& InOtherChain)
	{
		if (InQueryChain.BoneIndices.Num() == InOtherChain.BoneIndices.Num())
		{
			return InQueryIndex;
		}

		const double QueryParam = InQueryChain.Params[InQueryIndex];
		double ClosestDist = TNumericLimits<double>::Max();
		int32 EquivIndex = 0;
		for (int32 j = 0; j < InOtherChain.Params.Num(); ++j)
		{
			const double Dist = FMath::Abs(InOtherChain.Params[j] - QueryParam);
			if (Dist < ClosestDist)
			{
				ClosestDist = Dist;
				EquivIndex = j;
			}
		}
		return EquivIndex;
	}

	/** Compute the relative-rotation delta between two section endpoints, expressed relative to
	 * the section's ref pose. The caller decides which form to extract: the W>=0 normalized
	 * twist-only part for the Computed-path FastLerp (via ToSwingTwist + W-flip), and/or the
	 * scalar twist angle for the axis-invariant cross-rig correction (via GetTwistAngle).
	 *
	 * Extracting the scalar angle from this raw RelativeDelta — rather than from the post-
	 * normalize twist quat — preserves baseline numerical precision. The normalize divides
	 * by sqrt(1 - perp_swing^2), and `atan2(a/k, b/k)` is mathematically equal to
	 * `atan2(a, b)` but their FP precision diverges when k < 1 (i.e., when the section has a
	 * non-trivial swing component). For limbs that swing a lot (calves during foot plants,
	 * etc.) this matters; for clean uniaxial twist it doesn't. */
	FQuat ComputeSectionRelativeDelta(
		const FQuat& InParentRot,
		const FQuat& InChildRot,
		const FQuat& InRefRelativeRot)
	{
		const FQuat CurrentRelative = InParentRot.Inverse() * InChildRot;
		return CurrentRelative * InRefRelativeRot.Inverse();
	}
}

void FTwistChainHandler::DiscoverTwistBones(
	const int32 InParentBoneIdx,
	const FRetargetSkeleton& InSkeleton,
	const FResolvedBoneChain& InOwningChain,
	const FString& InNameFilter,
	TArray<int32>& OutBoneIndices,
	TArray<double>& OutParams,
	const double InSectionLength,
	const FVector& InSectionDirWorld,
	const FVector& InParentPosWorld)
{
	OutBoneIndices.Reset();
	OutParams.Reset();

	if (InSectionLength < UE_KINDA_SMALL_NUMBER)
	{
		return;
	}

	TArray<int32> DirectChildren;
	InSkeleton.GetChildrenIndices(InParentBoneIdx, DirectChildren);

	const TSet<int32> ChainBoneSet(InOwningChain.BoneIndices);
	const TArray<FTransform>& RetargetPose = InSkeleton.RetargetPoses.GetGlobalRetargetPose();
	const bool bHasNameFilter = !InNameFilter.IsEmpty();

	// Collect candidates as (BoneIdx, Param) pairs so we can sort by Param in one step
	// without the indirect-sort-then-walk-twice dance. Discovery order is skeleton-child
	// order, which doesn't match the section-axis order the algorithm needs.
	TArray<TPair<int32, double>, TInlineAllocator<8>> Candidates;

	for (const int32 ChildIdx : DirectChildren)
	{
		// skip bones that are part of the chain
		if (ChainBoneSet.Contains(ChildIdx))
		{
			continue;
		}

		// apply name filter (case-insensitive)
		if (bHasNameFilter)
		{
			const FString BoneName = InSkeleton.BoneNames[ChildIdx].ToString();
			if (!BoneName.Contains(InNameFilter, ESearchCase::IgnoreCase))
			{
				continue;
			}
		}

		// compute parametric position: project bone ref-pose position onto section axis
		const FVector BonePosWorld = RetargetPose[ChildIdx].GetLocation();
		const FVector OffsetFromParent = BonePosWorld - InParentPosWorld;
		const double ProjectedDistance = FVector::DotProduct(OffsetFromParent, InSectionDirWorld);
		const double Param = FMath::Clamp(ProjectedDistance / InSectionLength, 0.0, 1.0);

		Candidates.Emplace(ChildIdx, Param);
	}

	// Sort by parametric position. Required: InterpolateSourceCurve does a monotonic bracket
	// search, and section-twist application reads bones in section-axis order.
	Candidates.Sort([](const TPair<int32, double>& A, const TPair<int32, double>& B)
	{
		return A.Value < B.Value;
	});

	OutBoneIndices.Reserve(Candidates.Num());
	OutParams.Reserve(Candidates.Num());
	for (const TPair<int32, double>& Candidate : Candidates)
	{
		OutBoneIndices.Add(Candidate.Key);
		OutParams.Add(Candidate.Value);
	}
}

FQuat FTwistChainHandler::ComputeRefLocalRot(
	const int32 InBoneIdx,
	const int32 InParentIdx,
	const TArray<FTransform>& InRetargetPose)
{
	const FQuat ParentRot = InRetargetPose[InParentIdx].GetRotation();
	const FQuat BoneRot = InRetargetPose[InBoneIdx].GetRotation();
	return ParentRot.Inverse() * BoneRot;
}

bool FTwistChainHandler::BuildSection(
	const int32 InTargetSectionIdx,
	const FResolvedBoneChain& InSourceChain,
	const FResolvedBoneChain& InTargetChain,
	const FRetargetSkeleton& InSourceSkeleton,
	const FRetargetSkeleton& InTargetSkeleton,
	const FString& InNameFilter,
	FTwistSection& OutSection)
{
	const TArray<FTransform>& SourceRetargetPose = InSourceSkeleton.RetargetPoses.GetGlobalRetargetPose();
	const TArray<FTransform>& TargetRetargetPose = InTargetSkeleton.RetargetPoses.GetGlobalRetargetPose();

	const int32 TargetParentIdx = InTargetChain.BoneIndices[InTargetSectionIdx];
	const int32 TargetChildIdx = InTargetChain.BoneIndices[InTargetSectionIdx + 1];

	// compute target section axis and length from retarget pose
	const FVector TargetParentPos = TargetRetargetPose[TargetParentIdx].GetLocation();
	const FVector TargetChildPos = TargetRetargetPose[TargetChildIdx].GetLocation();
	const FVector TargetSectionVec = TargetChildPos - TargetParentPos;
	const double TargetSectionLength = TargetSectionVec.Size();
	const FVector TargetSectionDir = TargetSectionLength > UE_KINDA_SMALL_NUMBER
		? TargetSectionVec / TargetSectionLength
		: FVector::ZeroVector;

	// discover target twist bones in this section
	TArray<int32> TargetTwistBones;
	TArray<double> TargetTwistParams;
	DiscoverTwistBones(
		TargetParentIdx, InTargetSkeleton, InTargetChain, InNameFilter,
		TargetTwistBones, TargetTwistParams,
		TargetSectionLength, TargetSectionDir, TargetParentPos);

	if (TargetTwistBones.IsEmpty())
	{
		return false; // no twist bones in this target section
	}

	// find equivalent source section using parametric chain mapping
	const int32 SourceEquivIdx = FindEquivalentChainIndex(InTargetChain, InTargetSectionIdx, InSourceChain);
	const int32 SourceParentIdx = InSourceChain.BoneIndices[SourceEquivIdx];
	const int32 SourceChildIdx = InSourceChain.BoneIndices[FMath::Min(SourceEquivIdx + 1, InSourceChain.BoneIndices.Num() - 1)];

	// source section axis
	const FVector SourceParentPos = SourceRetargetPose[SourceParentIdx].GetLocation();
	const FVector SourceChildPos = SourceRetargetPose[SourceChildIdx].GetLocation();
	const FVector SourceSectionVec = SourceChildPos - SourceParentPos;
	const double SourceSectionLength = SourceSectionVec.Size();
	const FVector SourceSectionDir = SourceSectionLength > UE_KINDA_SMALL_NUMBER
		? SourceSectionVec / SourceSectionLength
		: FVector::ZeroVector;

	// discover source twist bones
	TArray<int32> SourceTwistBones;
	TArray<double> SourceTwistParams;
	DiscoverTwistBones(
		SourceParentIdx, InSourceSkeleton, InSourceChain, InNameFilter,
		SourceTwistBones, SourceTwistParams,
		SourceSectionLength, SourceSectionDir, SourceParentPos);

	// build the section
	OutSection.SourceParentIdx = SourceParentIdx;
	OutSection.SourceChildIdx = SourceChildIdx;
	OutSection.TargetParentIdx = TargetParentIdx;
	OutSection.TargetChildIdx = TargetChildIdx;

	// twist axes in parent bone's local space
	OutSection.SourceTwistAxisLocal = SourceRetargetPose[SourceParentIdx].InverseTransformVectorNoScale(SourceSectionDir);
	OutSection.TargetTwistAxisLocal = TargetRetargetPose[TargetParentIdx].InverseTransformVectorNoScale(TargetSectionDir);

	OutSection.SourceRefSectionLength = SourceSectionLength;
	OutSection.TargetRefSectionLength = TargetSectionLength;

	// source twist bone data
	OutSection.SourceBoneIndices = MoveTemp(SourceTwistBones);
	OutSection.SourceParams = MoveTemp(SourceTwistParams);
	const int32 NumSourceTwistBones = OutSection.SourceBoneIndices.Num();
	OutSection.SourceBoneParentIndices.SetNumUninitialized(NumSourceTwistBones);
	OutSection.SourceRefLocalRotations.Reserve(NumSourceTwistBones);
	for (int32 j = 0; j < NumSourceTwistBones; ++j)
	{
		const int32 BoneIdx = OutSection.SourceBoneIndices[j];
		const int32 ParentIdx = InSourceSkeleton.GetParentIndex(BoneIdx);
		OutSection.SourceBoneParentIndices[j] = ParentIdx;
		OutSection.SourceRefLocalRotations.Add(ComputeRefLocalRot(BoneIdx, ParentIdx, SourceRetargetPose));
	}

	// target twist bone data
	OutSection.TargetBoneIndices = MoveTemp(TargetTwistBones);
	OutSection.TargetParams = MoveTemp(TargetTwistParams);
	OutSection.TargetRefLocalRotations.Reserve(OutSection.TargetBoneIndices.Num());
	OutSection.TargetPerpOffsetsLocal.Reserve(OutSection.TargetBoneIndices.Num());
	for (const int32 BoneIdx : OutSection.TargetBoneIndices)
	{
		const int32 ParentIdx = InTargetSkeleton.GetParentIndex(BoneIdx);
		OutSection.TargetRefLocalRotations.Add(ComputeRefLocalRot(BoneIdx, ParentIdx, TargetRetargetPose));

		// perpendicular offset from section axis, stored in parent local space
		const FVector BoneOffsetWorld = TargetRetargetPose[BoneIdx].GetLocation() - TargetParentPos;
		const double AlongAxis = FVector::DotProduct(BoneOffsetWorld, TargetSectionDir);
		const FVector PerpOffsetWorld = BoneOffsetWorld - TargetSectionDir * AlongAxis;
		const FVector PerpOffsetLocal = TargetRetargetPose[TargetParentIdx].InverseTransformVectorNoScale(PerpOffsetWorld);
		OutSection.TargetPerpOffsetsLocal.Add(PerpOffsetLocal);
	}

	// cache ref pose relative rotation between endpoints (used by all sections)
	OutSection.TargetRefRelativeRot = ComputeRefLocalRot(TargetChildIdx, TargetParentIdx, TargetRetargetPose);
	OutSection.SourceRefRelativeRot = ComputeRefLocalRot(SourceChildIdx, SourceParentIdx, SourceRetargetPose);

	// initialize unwrap state
	OutSection.PreviousSourceTwistAngles.SetNumZeroed(OutSection.SourceBoneIndices.Num());
	OutSection.bUnwrapInitialized = false;

	return true;
}

bool FTwistChainHandler::Initialize(
	const FRetargetTwistChainSettings* InSettings,
	const FResolvedBoneChain& InSourceChain,
	const FResolvedBoneChain& InTargetChain,
	const FRetargetSkeleton& InSourceSkeleton,
	const FRetargetSkeleton& InTargetSkeleton,
	const FString& InNameFilter,
	FIKRigLogger& InLog)
{
	Settings = InSettings;
	SourceBoneChain = &InSourceChain;
	TargetBoneChain = &InTargetChain;
	Sections.Reset();

	const int32 NumTargetBones = InTargetChain.BoneIndices.Num();
	if (NumTargetBones < 2)
	{
		return false; // need at least 2 chain bones to form a section
	}

	// iterate over consecutive pairs of TARGET chain bones (sections)
	for (int32 i = 0; i < NumTargetBones - 1; ++i)
	{
		FTwistSection Section;
		if (BuildSection(i, InSourceChain, InTargetChain, InSourceSkeleton, InTargetSkeleton, InNameFilter, Section))
		{
			Sections.Add(MoveTemp(Section));
		}
	}

	// Assign each section's endpoint weights based on chain-position heuristic.
	//
	// Anatomical intent (2-section limb chain — e.g., upperarm / lowerarm / hand):
	//   - Proximal section ("upper", parent half): driven by the parent joint's twist
	//     (shoulder pronation/supination). Tent peaks at the parent, fades to 0 at the child.
	//     -> WeightAtParent = 1, WeightAtChild = 0.
	//   - Distal section ("lower", child half): driven by the child joint's twist
	//     (wrist supination). Tent peaks at the child, fades to 0 at the parent.
	//     -> WeightAtParent = 0, WeightAtChild = 1.
	//   - Single-section chains default to child-origin to preserve legacy biped behavior
	//     (one-section "arm" is treated like the distal lowerarm).
	//
	// For 3+ section chains this is a heuristic: the first half gets parent-origin, the second
	// half child-origin. Works well for limb-like topologies but may not match artist intent
	// for non-limb chains. The planned remediation is a user-facing chain-level weighting-mode
	// enum (Tent / FadeFromRoot / FadeFromTip / Uniform / Custom) that derives per-section
	// endpoint weights — the endpoint-weight data shape is the foundation for that, but the
	// enum itself is deferred (see session-limbtwist-cleanup.md).
	const int32 NumSections = Sections.Num();
	for (int32 i = 0; i < NumSections; ++i)
	{
		const bool bParentOrigin = (NumSections > 1) && (i < NumSections / 2);
		Sections[i].WeightAtParent = bParentOrigin ? 1.0 : 0.0;
		Sections[i].WeightAtChild  = bParentOrigin ? 0.0 : 1.0;
	}

	return !Sections.IsEmpty();
}

// Boundary fade (the extrapolation past the first/last source-bone param) is independent of
// Step 4's per-bone TwistWeight on purpose. The two fades operate on different domains:
// curve-extrap only fires in the gap between source-bone positions and the section boundary,
// where there's no source data to read; TwistWeight is linear across the whole section.
// Inside the active source-bone span, source data is taken verbatim — preserving fidelity to
// the animator's intent in the region where the source actually has twist information.
// Unifying the two would either under-apply source data in the active region or break the
// boundary conditions at the unmapped end.
double FTwistChainHandler::InterpolateSourceCurve(
	const TConstArrayView<double> InSourceAngles,
	const TArray<double>& InSourceParams,
	const double InTargetParam,
	const bool bParentOrigin)
{
	if (InSourceAngles.IsEmpty())
	{
		return 0.0;
	}

	if (bParentOrigin)
	{
		// parent-origin: twist is highest near parent (param 0), fades toward child (param 1)
		if (InSourceAngles.Num() == 1)
		{
			// single source bone: hold value from param 0 to bone, ramp toward 0 at param 1
			if (InTargetParam <= InSourceParams[0])
			{
				return InSourceAngles[0];
			}
			const double Remaining = 1.0 - InSourceParams[0];
			if (Remaining < UE_DOUBLE_SMALL_NUMBER)
			{
				return InSourceAngles[0];
			}
			const double Alpha = FMath::Clamp((InTargetParam - InSourceParams[0]) / Remaining, 0.0, 1.0);
			return FMath::Lerp(InSourceAngles[0], 0.0, Alpha);
		}

		// below first source bone: hold first value (twist at max near parent)
		if (InTargetParam <= InSourceParams[0])
		{
			return InSourceAngles[0];
		}

		// above last source bone: ramp from last value toward 0 at param 1.0
		if (InTargetParam >= InSourceParams.Last())
		{
			const double Remaining = 1.0 - InSourceParams.Last();
			if (Remaining < UE_DOUBLE_SMALL_NUMBER)
			{
				return InSourceAngles.Last();
			}
			const double Alpha = FMath::Clamp(
				(InTargetParam - InSourceParams.Last()) / Remaining, 0.0, 1.0);
			return FMath::Lerp(InSourceAngles.Last(), 0.0, Alpha);
		}
	}
	else
	{
		// child-origin: twist is highest near child (param 1), zero near parent (param 0)
		if (InSourceAngles.Num() == 1)
		{
			// single source bone: scale proportionally from 0 at parent
			const double SourceParam = FMath::Max(InSourceParams[0], UE_DOUBLE_SMALL_NUMBER);
			return InSourceAngles[0] * (InTargetParam / SourceParam);
		}

		// below first source bone: ramp from 0
		if (InTargetParam <= InSourceParams[0])
		{
			const double SourceParam = FMath::Max(InSourceParams[0], UE_DOUBLE_SMALL_NUMBER);
			return InSourceAngles[0] * (InTargetParam / SourceParam);
		}

		// above last source bone: hold last value
		if (InTargetParam >= InSourceParams.Last())
		{
			return InSourceAngles.Last();
		}
	}

	// linear interpolation between bracketing source bones (same for both directions)
	for (int32 i = 0; i < InSourceParams.Num() - 1; ++i)
	{
		if (InTargetParam <= InSourceParams[i + 1])
		{
			const double Range = InSourceParams[i + 1] - InSourceParams[i];
			const double LerpAlpha = Range > UE_DOUBLE_SMALL_NUMBER
				? (InTargetParam - InSourceParams[i]) / Range
				: 0.0;
			return FMath::Lerp(InSourceAngles[i], InSourceAngles[i + 1], LerpAlpha);
		}
	}

	return InSourceAngles.Last();
}

double FTwistChainHandler::UnwrapAngle(const double InNewAngle, const double InPreviousAngle)
{
	// snap InNewAngle to the closest equivalent within PI of InPreviousAngle
	// handles any number of revolutions (scrubbing, large frame jumps)
	const double Delta = InNewAngle - InPreviousAngle;
	const double Unwrapped = InNewAngle - FMath::RoundToDouble(Delta / UE_TWO_PI) * UE_TWO_PI;
	// if unwrapped drifted more than a full revolution from canonical, snap back
	// visually identical (same rotation mod 2PI) but prevents persistent bad states
	if (FMath::Abs(Unwrapped - InNewAngle) > UE_TWO_PI)
	{
		return InNewAngle;
	}
	return Unwrapped;
}

void FTwistChainHandler::ExtractSourceTwistCurve(
	FTwistSection& InOutSection,
	const TArray<FTransform>& InSourceGlobalPose,
	TArray<double, TInlineAllocator<4>>& OutAngles)
{
	const int32 NumSourceBones = InOutSection.SourceBoneIndices.Num();
	OutAngles.Reset();
	OutAngles.Reserve(NumSourceBones);
	for (int32 j = 0; j < NumSourceBones; ++j)
	{
		const int32 SourceBoneIdx = InOutSection.SourceBoneIndices[j];
		const int32 SourceParentBoneIdx = InOutSection.SourceBoneParentIndices[j];

		// local rotation via direct quat math (skip full transform inverse)
		const FQuat CurrentLocalRot = InSourceGlobalPose[SourceParentBoneIdx].GetRotation().Inverse()
			* InSourceGlobalPose[SourceBoneIdx].GetRotation();

		// delta from ref pose
		const FQuat DeltaRot = CurrentLocalRot * InOutSection.SourceRefLocalRotations[j].Inverse();

		double TwistAngle = DeltaRot.GetTwistAngle(InOutSection.SourceTwistAxisLocal);

		// Unconditional unwrap: snaps to the closest equivalent within ±PI of the previous
		// frame. OnPlaybackReset() is the escape hatch for hard cuts.
		if (InOutSection.bUnwrapInitialized)
		{
			TwistAngle = UnwrapAngle(TwistAngle, InOutSection.PreviousSourceTwistAngles[j]);
		}
		InOutSection.PreviousSourceTwistAngles[j] = TwistAngle;

		OutAngles.Add(TwistAngle);
	}

	InOutSection.bUnwrapInitialized = true;
}

void FTwistChainHandler::ApplyTwistToTargetBones(
	const FTwistSection& InSection,
	const FRetargetSkeleton& InTargetSkeleton,
	const TConstArrayView<double> InSourceTwistAngles,
	const FQuat& InCorrectionQuat,
	const double InEffectiveAlpha,
	const double InEffectiveBlendToSource,
	TArray<FTransform>& OutTargetGlobalPose)
{
	const FQuat TargetParentRot = OutTargetGlobalPose[InSection.TargetParentIdx].GetRotation();
	const FVector TargetParentPos = OutTargetGlobalPose[InSection.TargetParentIdx].GetLocation();
	const FVector TargetChildPos = OutTargetGlobalPose[InSection.TargetChildIdx].GetLocation();
	const FVector SectionVec = TargetChildPos - TargetParentPos;

	// Fade direction: curve extrapolation and the per-bone apply-weight share a single
	// "which end is the source" signal, derived from the endpoint weights set by Initialize.
	const bool bParentOrigin = InSection.WeightAtParent > InSection.WeightAtChild;
	const bool bSkipFromSource = FMath::IsNearlyZero(InEffectiveBlendToSource);

	const int32 NumTargetBones = InSection.TargetBoneIndices.Num();
	for (int32 j = 0; j < NumTargetBones; ++j)
	{
		const int32 TargetBoneIdx = InSection.TargetBoneIndices[j];
		const double Param = InSection.TargetParams[j];
		const double TwistWeight = FMath::Lerp(InSection.WeightAtParent, InSection.WeightAtChild, Param);
		const double WeightedAlpha = TwistWeight * InEffectiveAlpha;

		// ---- ROTATION ----
		// Always compute ComputedQuat
		const FQuat ComputedQuat = FQuat::FastLerp(FQuat::Identity, InSection.TargetSectionTwistQuat, WeightedAlpha).GetNormalized();

		FQuat FromSourceQuat = ComputedQuat;
		if (!bSkipFromSource)
		{
			const double SourceCurveAngle = InterpolateSourceCurve(InSourceTwistAngles, InSection.SourceParams, Param, bParentOrigin);
			const FQuat SourceCurveQuat(InSection.TargetTwistAxisLocal, SourceCurveAngle * InEffectiveAlpha);
			const FQuat ScaledCorrection = FQuat::FastLerp(FQuat::Identity, InCorrectionQuat, WeightedAlpha).GetNormalized();
			FromSourceQuat = SourceCurveQuat * ScaledCorrection;
		}

		const FQuat TwistQuat = FQuat::FastLerp(ComputedQuat, FromSourceQuat, InEffectiveBlendToSource).GetNormalized();
		const FQuat NewLocalRot = InSection.TargetRefLocalRotations[j] * TwistQuat;

		// ---- TRANSLATION ----
		const FVector PerpOffsetWorld = TargetParentRot.RotateVector(InSection.TargetPerpOffsetsLocal[j]);
		const FVector NewPosWorld = TargetParentPos + SectionVec * Param + PerpOffsetWorld;

		// ---- BUILD GLOBAL TRANSFORM ----
		const FQuat NewGlobalRot = TargetParentRot * NewLocalRot;
		FTransform NewGlobalTransform(NewGlobalRot, NewPosWorld, OutTargetGlobalPose[TargetBoneIdx].GetScale3D());

		InTargetSkeleton.SetGlobalTransformAndUpdateChildren(
			TargetBoneIdx,
			NewGlobalTransform,
			OutTargetGlobalPose);
	}
}

void FTwistChainHandler::DistributeTwist(
	const TArray<FTransform>& InSourceGlobalPose,
	const FRetargetSkeleton& InSourceSkeleton,
	const FRetargetSkeleton& InTargetSkeleton,
	TArray<FTransform>& OutTargetGlobalPose,
	const double InGlobalAlpha)
{
	// Orchestrates per-section twist distribution. Each section maps to a single source
	// section via parametric chain mapping (1:1 for equal-size chains, closest-param
	// otherwise — see Initialize). The per-section model is kept deliberately: section
	// boundaries are kinematic discontinuities (different rotation-source joints), so
	// cross-section interpolation would smear source data across joints that don't share a
	// twist axis. In topology-mismatch retargeting (3->2, 4->3 chains) source data in
	// unmapped sections is dropped; the planned remediation is a chain-level source-twist
	// curve sampled per chain rather than per section.
	if (!Settings || !Settings->bEnableTwist)
	{
		return;
	}

	const double EffectiveAlpha = Settings->TwistAlpha * InGlobalAlpha;
	if (EffectiveAlpha < UE_KINDA_SMALL_NUMBER)
	{
		return;
	}

	const double BlendToSource = FMath::Clamp(Settings->BlendToSource, 0.0, 1.0);
	const bool bSkipSourceExtraction = BlendToSource < UE_DOUBLE_SMALL_NUMBER;

	TArray<double, TInlineAllocator<4>> SourceTwistAngles;

	for (FTwistSection& Section : Sections)
	{
		if (!Section.HasTargetTwistBones())
		{
			continue;
		}

		// ---- Step 1: source twist curve (per source twist bone, parent-local) ----
		const bool bRunSourceExtraction = Section.HasSourceTwistBones() && !bSkipSourceExtraction;
		if (bRunSourceExtraction)
		{
			ExtractSourceTwistCurve(Section, InSourceGlobalPose, SourceTwistAngles);
		}
		else
		{
			SourceTwistAngles.Reset();
		}

		// ---- Step 2: section twist (target quat for FastLerp; scalar correction for cross-rig subtraction) ----
		// The helper returns the raw relative-rotation delta. Target side extracts both the
		// W>=0 normalized twist quat (for the Computed-path FastLerp downstream) and a scalar
		// angle; source side needs only the scalar. Calling GetTwistAngle directly on the raw
		// delta — rather than on the post-normalize twist quat — preserves baseline numerical
		// precision regardless of how much swing the section has.
		const FQuat TargetDelta = ComputeSectionRelativeDelta(
			OutTargetGlobalPose[Section.TargetParentIdx].GetRotation(),
			OutTargetGlobalPose[Section.TargetChildIdx].GetRotation(),
			Section.TargetRefRelativeRot);

		// Decompose target delta into swing + twist; W-flip to W>=0 hemisphere so the
		// downstream FastLerp interpolates the short way (Q and -Q are the same rotation but
		// FastLerp treats them differently).
		FQuat TargetSwing;
		FQuat TargetTwist;
		TargetDelta.ToSwingTwist(Section.TargetTwistAxisLocal, TargetSwing, TargetTwist);
		if (TargetTwist.W < 0.0)
		{
			TargetTwist = -TargetTwist;
		}
		Section.TargetSectionTwistQuat = TargetTwist;

		FQuat CorrectionQuat = FQuat::Identity;
		if (bRunSourceExtraction)
		{
			// Axis-invariant scalar correction: subtract source-side scalar from target-side
			// scalar, rebuild a quat about the target axis.
			const FQuat SourceDelta = ComputeSectionRelativeDelta(
				InSourceGlobalPose[Section.SourceParentIdx].GetRotation(),
				InSourceGlobalPose[Section.SourceChildIdx].GetRotation(),
				Section.SourceRefRelativeRot);
			const double TargetAngle = TargetDelta.GetTwistAngle(Section.TargetTwistAxisLocal);
			const double SourceAngle = SourceDelta.GetTwistAngle(Section.SourceTwistAxisLocal);
			const double CorrectionAngle = FMath::UnwindRadians(TargetAngle - SourceAngle);
			CorrectionQuat = FQuat(Section.TargetTwistAxisLocal, CorrectionAngle);
		}

		// ---- Step 3: apply to target twist bones (empty-source -> Computed fallback) ----
		const double EffectiveBlendToSource = bRunSourceExtraction ? BlendToSource : 0.0;
		ApplyTwistToTargetBones(
			Section,
			InTargetSkeleton,
			SourceTwistAngles,
			CorrectionQuat,
			EffectiveAlpha,
			EffectiveBlendToSource,
			OutTargetGlobalPose);
	}
}

void FTwistChainHandler::ResetUnwrapState()
{
	for (FTwistSection& Section : Sections)
	{
		for (double& Angle : Section.PreviousSourceTwistAngles)
		{
			Angle = 0.0;
		}
		Section.bUnwrapInitialized = false;
	}
}

// ------------------------------------------------------------------------------------------------
// FRetargetTwistChainSettings
// ------------------------------------------------------------------------------------------------

bool FRetargetTwistChainSettings::operator==(const FRetargetTwistChainSettings& Other) const
{
	return bEnableTwist == Other.bEnableTwist
		&& FMath::IsNearlyEqualByULP(BlendToSource, Other.BlendToSource)
		&& FMath::IsNearlyEqualByULP(TwistAlpha, Other.TwistAlpha);
}

// ------------------------------------------------------------------------------------------------
// FIKRetargetLimbTwistOpSettings
// ------------------------------------------------------------------------------------------------

const UClass* FIKRetargetLimbTwistOpSettings::GetControllerType() const
{
	return UIKRetargetLimbTwistController::StaticClass();
}

void FIKRetargetLimbTwistOpSettings::CopySettingsAtRuntime(const FIKRetargetOpSettingsBase* InSettingsToCopyFrom)
{
	const TArray<FName> PropertiesToIgnore = {
		GET_MEMBER_NAME_CHECKED(FIKRetargetLimbTwistOpSettings, ChainsToTwist)
	};
	FIKRetargetOpBase::CopyStructProperties(
		FIKRetargetLimbTwistOpSettings::StaticStruct(),
		InSettingsToCopyFrom,
		this,
		PropertiesToIgnore);

	const FIKRetargetLimbTwistOpSettings* NewSettings =
		reinterpret_cast<const FIKRetargetLimbTwistOpSettings*>(InSettingsToCopyFrom);
	IKRetargetOpUtils::CopyChainSettingsAtRuntime(NewSettings->ChainsToTwist, ChainsToTwist);
}

// ------------------------------------------------------------------------------------------------
// FIKRetargetLimbTwistOp
// ------------------------------------------------------------------------------------------------

bool FIKRetargetLimbTwistOp::Initialize(
	const FIKRetargetProcessor& InProcessor,
	const FRetargetSkeleton& InSourceSkeleton,
	const FTargetSkeleton& InTargetSkeleton,
	const FIKRetargetOpBase* InParentOp,
	FIKRigLogger& InLog)
{
	bIsInitialized = false;
	ChainHandlers.Reset();

	const FRetargeterBoneChains& BoneChains = InProcessor.GetBoneChains();

	for (const FRetargetTwistChainSettings& ChainSettings : Settings.ChainsToTwist)
	{
		if (!ChainSettings.bEnableTwist)
		{
			continue;
		}

		// resolve target chain
		const FResolvedBoneChain* TargetBoneChain = BoneChains.GetResolvedBoneChainByName(
			ChainSettings.TargetChainName,
			ERetargetSourceOrTarget::Target,
			Settings.IKRigAsset);
		if (TargetBoneChain == nullptr)
		{
			InLog.LogWarning(FText::Format(
				LOCTEXT("MissingTargetChain", "Twist Distribution: missing target chain '{0}'."),
				FText::FromName(ChainSettings.TargetChainName)));
			continue;
		}

		// resolve mapped source chain
		const FName SourceChainName = ChainMapping.GetChainMappedTo(
			ChainSettings.TargetChainName, ERetargetSourceOrTarget::Target);
		const FResolvedBoneChain* SourceBoneChain = BoneChains.GetResolvedBoneChainByName(
			SourceChainName, ERetargetSourceOrTarget::Source);
		if (SourceBoneChain == nullptr)
		{
			InLog.LogWarning(FText::Format(
				LOCTEXT("MissingSourceChain", "Twist Distribution: missing source chain for target '{0}'."),
				FText::FromName(ChainSettings.TargetChainName)));
			continue;
		}

		// initialize handler
		FTwistChainHandler Handler;
		const bool bHandlerInitialized = Handler.Initialize(
			&ChainSettings,
			*SourceBoneChain,
			*TargetBoneChain,
			InSourceSkeleton,
			InTargetSkeleton,
			Settings.TwistBoneNameFilter,
			InLog);

		if (bHandlerInitialized)
		{
			ChainHandlers.Add(MoveTemp(Handler));
		}
	}

	bIsInitialized = !ChainHandlers.IsEmpty();
	return bIsInitialized;
}

void FIKRetargetLimbTwistOp::Run(
	FIKRetargetProcessor& InProcessor,
	const double InDeltaTime,
	const TArray<FTransform>& InSourceGlobalPose,
	TArray<FTransform>& OutTargetGlobalPose)
{
	const FRetargetSkeleton& SourceSkeleton = InProcessor.GetSkeleton(ERetargetSourceOrTarget::Source);
	const FTargetSkeleton& TargetSkeleton = InProcessor.GetTargetSkeleton();

#if WITH_EDITOR
	// snapshot pre-twist positions for translation displacement debug visualization
	TMap<int32, FVector> PreTwistPositions;
	if (Settings.bDebugDraw && Settings.bDrawTranslation)
	{
		for (const FTwistChainHandler& Handler : ChainHandlers)
		{
			if (!Handler.Settings || !Handler.Settings->bEnableTwist)
			{
				continue;
			}
			for (const FTwistSection& Section : Handler.Sections)
			{
				for (const int32 BoneIdx : Section.TargetBoneIndices)
				{
					PreTwistPositions.Add(BoneIdx, OutTargetGlobalPose[BoneIdx].GetLocation());
				}
			}
		}
	}
#endif

	for (FTwistChainHandler& Handler : ChainHandlers)
	{
		Handler.DistributeTwist(
			InSourceGlobalPose,
			SourceSkeleton,
			TargetSkeleton,
			OutTargetGlobalPose,
			Settings.Alpha);
	}

#if WITH_EDITOR
	// cache debug data after all twist distribution is complete
	if (Settings.bDebugDraw)
	{
		DebugDrawInfo.Sections.Reset();
		for (const FTwistChainHandler& Handler : ChainHandlers)
		{
			if (!Handler.Settings || !Handler.Settings->bEnableTwist)
			{
				continue;
			}

			for (const FTwistSection& Section : Handler.Sections)
			{
				FTwistDebugSection DebugSection;
				DebugSection.bEnabled = Section.HasTargetTwistBones();
				DebugSection.ParentPos = OutTargetGlobalPose[Section.TargetParentIdx].GetLocation();
				DebugSection.ChildPos = OutTargetGlobalPose[Section.TargetChildIdx].GetLocation();
				const FVector SectionVec = DebugSection.ChildPos - DebugSection.ParentPos;
				DebugSection.TwistAxis = SectionVec.GetSafeNormal();

				for (int32 j = 0; j < Section.TargetBoneIndices.Num(); ++j)
				{
					const int32 BoneIdx = Section.TargetBoneIndices[j];
					FTwistDebugBone DebugBone;
					DebugBone.Position = OutTargetGlobalPose[BoneIdx].GetLocation();
					DebugBone.Param = Section.TargetParams[j];

					// pre-twist position for translation displacement visualization
					if (const FVector* PrePos = PreTwistPositions.Find(BoneIdx))
					{
						DebugBone.RefPosition = *PrePos;
					}
					else
					{
						DebugBone.RefPosition = DebugBone.Position;
					}

					// extract the applied twist angle from the current transform
					const FQuat ParentRot = OutTargetGlobalPose[Section.TargetParentIdx].GetRotation();
					const FQuat CurrentLocalRot = ParentRot.Inverse() * OutTargetGlobalPose[BoneIdx].GetRotation();
					const FQuat DeltaRot = CurrentLocalRot * Section.TargetRefLocalRotations[j].Inverse();
					DebugBone.TwistAngleDeg = FMath::RadiansToDegrees(DeltaRot.GetTwistAngle(Section.TargetTwistAxisLocal));

					DebugSection.TwistBones.Add(DebugBone);
				}
				DebugDrawInfo.Sections.Add(MoveTemp(DebugSection));
			}
		}
		DebugDrawInfo.bValid = true;
	}
	else
	{
		DebugDrawInfo.bValid = false;
	}
#endif
}

void FIKRetargetLimbTwistOp::OnPlaybackReset()
{
	for (FTwistChainHandler& Handler : ChainHandlers)
	{
		Handler.ResetUnwrapState();
	}
}

void FIKRetargetLimbTwistOp::OnAddedToStack(
	const UIKRetargeter* InRetargetAsset,
	const FIKRetargetOpBase* InParentOp)
{
	const UIKRigDefinition* SourceIKRig = InRetargetAsset->GetIKRig(ERetargetSourceOrTarget::Source);
	const UIKRigDefinition* TargetIKRig = InRetargetAsset->GetIKRig(ERetargetSourceOrTarget::Target);
	ApplyIKRigs(SourceIKRig, TargetIKRig);

	static bool bForceRemap = true;
	ChainMapping.AutoMapChains(EAutoMapChainType::Fuzzy, bForceRemap);

	// seed with common limb chains only (user manages the list from here)
	if (Settings.ChainsToTwist.IsEmpty() && ChainMapping.IsReady())
	{
		static const FName DefaultChains[] = {
			FName("LeftArm"), FName("RightArm"), FName("LeftLeg"), FName("RightLeg")
		};

		const TArray<FBoneChain>& AllTargetChains = Settings.IKRigAsset->GetRetargetChains();
		TSet<FName> AvailableChains;
		for (const FBoneChain& Chain : AllTargetChains)
		{
			AvailableChains.Add(Chain.ChainName);
		}

		for (const FName& ChainName : DefaultChains)
		{
			if (AvailableChains.Contains(ChainName))
			{
				Settings.ChainsToTwist.Emplace(ChainName);
			}
		}
	}
}

void FIKRetargetLimbTwistOp::OnAssignIKRig(
	const ERetargetSourceOrTarget SourceOrTarget,
	const UIKRigDefinition* InIKRig,
	const FIKRetargetOpBase* InParentOp)
{
	const bool bAssignedSource = SourceOrTarget == ERetargetSourceOrTarget::Source;
	const UIKRigDefinition* SourceIKRig = bAssignedSource ? InIKRig : ChainMapping.GetIKRig(ERetargetSourceOrTarget::Source);
	const bool bAssignedTarget = SourceOrTarget == ERetargetSourceOrTarget::Target;
	const UIKRigDefinition* TargetIKRig = bAssignedTarget ? InIKRig : ChainMapping.GetIKRig(ERetargetSourceOrTarget::Target);
	ApplyIKRigs(SourceIKRig, TargetIKRig);

	static bool bForceRemap = false;
	ChainMapping.AutoMapChains(EAutoMapChainType::Fuzzy, bForceRemap);
}

FIKRetargetOpSettingsBase* FIKRetargetLimbTwistOp::GetSettings()
{
	return &Settings;
}

const UScriptStruct* FIKRetargetLimbTwistOp::GetSettingsType() const
{
	return FIKRetargetLimbTwistOpSettings::StaticStruct();
}

const UScriptStruct* FIKRetargetLimbTwistOp::GetType() const
{
	return FIKRetargetLimbTwistOp::StaticStruct();
}

const UIKRigDefinition* FIKRetargetLimbTwistOp::GetCustomTargetIKRig() const
{
	return Settings.IKRigAsset;
}

FRetargetChainMapping* FIKRetargetLimbTwistOp::GetChainMapping()
{
	return &ChainMapping;
}

void FIKRetargetLimbTwistOp::OnTargetChainRenamed(const FName InOldChainName, const FName InNewChainName)
{
	for (FRetargetTwistChainSettings& ChainSettings : Settings.ChainsToTwist)
	{
		if (ChainSettings.TargetChainName == InOldChainName)
		{
			ChainSettings.TargetChainName = InNewChainName;
		}
	}
}

void FIKRetargetLimbTwistOp::OnReinitPropertyEdited(const FPropertyChangedEvent* InPropertyChangedEvent)
{
	const UIKRigDefinition* SourceIKRig = ChainMapping.GetIKRig(ERetargetSourceOrTarget::Source);
	const UIKRigDefinition* TargetIKRig = Settings.IKRigAsset;
	ApplyIKRigs(SourceIKRig, TargetIKRig);
}

#if WITH_EDITOR
FText FIKRetargetLimbTwistOp::GetWarningMessage() const
{
	if (!bIsInitialized && Settings.ChainsToTwist.IsEmpty())
	{
		return LOCTEXT("NoChainsAssigned", "Not initialized. No chains assigned.");
	}

	return FIKRetargetOpBase::GetWarningMessage();
}

void FIKRetargetLimbTwistOp::ResetChainSettingsToDefault(const FName& InChainName)
{
	IKRetargetOpUtils::ResetChainSettingsToDefault(Settings.ChainsToTwist, InChainName);
}

bool FIKRetargetLimbTwistOp::AreChainSettingsAtDefault(const FName& InChainName)
{
	return IKRetargetOpUtils::AreChainSettingsAtDefault(Settings.ChainsToTwist, InChainName);
}

uint8* FIKRetargetLimbTwistOp::GetChainSettingsMemory(const FName InChainName)
{
	return IKRetargetOpUtils::GetChainSettingsMemory(Settings.ChainsToTwist, InChainName);
}

void FIKRetargetLimbTwistOp::GetOverrideableProperties(TSharedPtr<FRetargetPropertyOverrideNode>& OutRootNode) const
{
	// base class implementation handles top-level settings
	// per-chain sub-menus require FRetargetPropertyOverrideNode::AddPropertiesFromStruct which is not
	// exported from IKRig, so we rely on the default flat property list for now
	FIKRetargetOpBase::GetOverrideableProperties(OutRootNode);
}

void FIKRetargetLimbTwistOp::DebugDraw(
	FPrimitiveDrawInterface* InPDI,
	const FTransform& InSourceTransform,
	const FTransform& InTargetTransform,
	const double InComponentScale,
	const FIKRetargetDebugDrawState& InEditorState) const
{
	if (!DebugDrawInfo.bValid)
	{
		return;
	}

	static const FLinearColor SectionAxisColor(0.4f, 0.4f, 0.4f);		// grey for section lines
	static const FLinearColor TwistBoneColor = FLinearColor::Yellow;	// twist bone positions
	static const FLinearColor TwistArcColor = FLinearColor::Green;		// twist angle arc
	static const FLinearColor ZeroTwistColor(0.2f, 0.2f, 0.8f);		// zero-twist reference line
	static const FLinearColor TranslationColor(1.0f, 0.4f, 0.1f);		// orange for translation displacement

	const float Thickness = static_cast<float>(Settings.DebugDrawThickness);
	const float ArcThickness = Thickness * 1.25f;
	const float PointSz = static_cast<float>(Settings.DebugDrawSize) * 2.0f;
	const double ArcRadius = Settings.DebugDrawSize * InComponentScale;

	for (const FTwistDebugSection& Section : DebugDrawInfo.Sections)
	{
		const FVector ParentWS = InTargetTransform.TransformPosition(Section.ParentPos);
		const FVector ChildWS = InTargetTransform.TransformPosition(Section.ChildPos);

		if (Settings.bDrawSectionAxes)
		{
			// draw section axis line (parent chain bone -> child chain bone)
			DrawDashedLine(InPDI, ParentWS, ChildWS, SectionAxisColor, 2.0f, SDPG_Foreground);

			// draw endpoint markers
			InPDI->DrawPoint(ParentWS, SectionAxisColor, PointSz * 0.6f, SDPG_Foreground);
			InPDI->DrawPoint(ChildWS, SectionAxisColor, PointSz * 0.6f, SDPG_Foreground);
		}

		if (!Section.bEnabled)
		{
			continue;
		}

		const FVector SectionDir = (ChildWS - ParentWS).GetSafeNormal();

		// build a perpendicular frame for drawing arcs
		FVector ArcUp, ArcRight;
		SectionDir.FindBestAxisVectors(ArcUp, ArcRight);

		for (const FTwistDebugBone& Bone : Section.TwistBones)
		{
			const FVector BoneWS = InTargetTransform.TransformPosition(Bone.Position);

			if (Settings.bDrawTwistBones)
			{
				// draw twist bone point
				InPDI->DrawPoint(BoneWS, TwistBoneColor, PointSz, SDPG_Foreground);

				// draw connecting line from bone to section axis (shows perpendicular offset)
				const FVector OnAxis = ParentWS + SectionDir * FVector::DotProduct(BoneWS - ParentWS, SectionDir);
				InPDI->DrawLine(OnAxis, BoneWS, TwistBoneColor, SDPG_Foreground, Thickness * 0.5f);
			}

			if (Settings.bDrawTwistArcs)
			{
				// draw twist angle arc
				const double AngleRad = FMath::DegreesToRadians(Bone.TwistAngleDeg);
				if (FMath::Abs(AngleRad) > UE_KINDA_SMALL_NUMBER)
				{
					// zero-twist reference spoke
					const FVector RefEnd = BoneWS + ArcUp * ArcRadius;
					InPDI->DrawLine(BoneWS, RefEnd, ZeroTwistColor, SDPG_Foreground, Thickness * 0.5f);

					// draw the arc as line segments
					constexpr int32 ArcSegments = 16;
					const double AngleStep = AngleRad / ArcSegments;
					FVector PrevPoint = RefEnd;
					for (int32 s = 1; s <= ArcSegments; ++s)
					{
						const double Theta = AngleStep * s;
						const FVector ArcPoint = BoneWS
							+ (ArcUp * FMath::Cos(Theta) + ArcRight * FMath::Sin(Theta)) * ArcRadius;
						InPDI->DrawLine(PrevPoint, ArcPoint, TwistArcColor, SDPG_Foreground, ArcThickness);
						PrevPoint = ArcPoint;
					}

					// draw final spoke to show the twist endpoint
					InPDI->DrawLine(BoneWS, PrevPoint, TwistArcColor, SDPG_Foreground, Thickness);
				}
			}

			if (Settings.bDrawTranslation)
			{
				// draw translation displacement: line from FK position to final twist position
				const FVector RefWS = InTargetTransform.TransformPosition(Bone.RefPosition);
				const double Displacement = FVector::Dist(RefWS, BoneWS);
				if (Displacement > UE_KINDA_SMALL_NUMBER)
				{
					InPDI->DrawLine(RefWS, BoneWS, TranslationColor, SDPG_Foreground, Thickness);
					InPDI->DrawPoint(RefWS, TranslationColor, PointSz * 0.5f, SDPG_Foreground);
				}
			}
		}
	}
}
#endif

void FIKRetargetLimbTwistOp::ApplyIKRigs(
	const UIKRigDefinition* InSourceIKRig,
	const UIKRigDefinition* InTargetIKRig)
{
	Settings.IKRigAsset = InTargetIKRig;
	ChainMapping.ReinitializeWithIKRigs(InSourceIKRig, InTargetIKRig);

	if (!ChainMapping.IsReady() || !Settings.IKRigAsset)
	{
		return;
	}

	// remove user entries that reference chains no longer in the IK Rig
	const TArray<FBoneChain>& AllTargetChains = Settings.IKRigAsset->GetRetargetChains();
	TSet<FName> AvailableChains;
	for (const FBoneChain& Chain : AllTargetChains)
	{
		AvailableChains.Add(Chain.ChainName);
	}

	Settings.ChainsToTwist.RemoveAll([&AvailableChains](const FRetargetTwistChainSettings& InChainSettings)
	{
		return !AvailableChains.Contains(InChainSettings.TargetChainName);
	});
	// NOTE: we intentionally do NOT add all chains here — the user manages the list manually
}

// ------------------------------------------------------------------------------------------------
// UIKRetargetLimbTwistController
// ------------------------------------------------------------------------------------------------

FIKRetargetLimbTwistOpSettings UIKRetargetLimbTwistController::GetSettings()
{
	if (!HasOpSettings(TEXT("GetSettings")))
	{
		return {};
	}
	return *reinterpret_cast<FIKRetargetLimbTwistOpSettings*>(OpSettingsToControl);
}

void UIKRetargetLimbTwistController::SetSettings(FIKRetargetLimbTwistOpSettings InSettings)
{
	if (!HasOpSettings(TEXT("SetSettings")))
	{
		return;
	}
	ApplySettings(TEXT("SetSettings"), FIKRetargetLimbTwistOpSettings::StaticStruct(), InSettings);
}

#undef LOCTEXT_NAMESPACE
