// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineFrameData.h"
#include "CoreGlobals.h"
#include "Templates/UnrealTemplate.h"
#include "AnimGenOfflineGenerationTiming.h"
#include "AnimGenOfflineLog.h"
#include "ReferenceSkeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimSequence.h"

#if WITH_EDITOR
#include "BoneContainer.h"
#include "BonePose.h"
#include "Animation/AnimationPoseData.h"
#include "Animation/AttributesRuntime.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#endif

#define LOCTEXT_NAMESPACE "AnimGenOfflineFrameData"

FAnimGenOfflineFrameData::FAnimGenOfflineFrameData() = default;

FAnimGenOfflineFrameData::FAnimGenOfflineFrameData(int32 InNumFrames, const TArray<FName>& InBones, FFrameRate InFrameRate)
{
	check(InNumFrames > 0);
	check(InBones.Num() > 0);
	check(InFrameRate.IsValid());

	NumFrames = InNumFrames;
	BoneNames = InBones;
	FrameRate = InFrameRate;

	Transforms.SetNum(NumFrames * BoneNames.Num());
}

const TArray<FName>& FAnimGenOfflineFrameData::GetBoneNames() const
{
	return BoneNames;
}

FName FAnimGenOfflineFrameData::GetBoneName(int32 BoneIndex) const
{
	checkf(BoneNames.IsValidIndex(BoneIndex), TEXT("BoneIndex %d out of range [0, %d)"), BoneIndex, BoneNames.Num());
	return BoneNames[BoneIndex];
}

const FFrameRate& FAnimGenOfflineFrameData::GetFrameRate() const
{
	return FrameRate;
}

int32 FAnimGenOfflineFrameData::GetNumBones() const
{
	return BoneNames.Num();
}

int32 FAnimGenOfflineFrameData::GetNumFrames() const
{
	return NumFrames;
}

bool FAnimGenOfflineFrameData::IsValid() const
{
	return FrameRate.IsValid() && BoneNames.Num() > 0 && NumFrames > 0;
}

TArrayView<FTransform> FAnimGenOfflineFrameData::GetTransformsForFrame(int32 FrameIndex)
{
	checkf(FrameIndex >= 0 && FrameIndex < NumFrames, TEXT("FrameIndex %d out of range [0, %d)"), FrameIndex, NumFrames);
	return TArrayView<FTransform>(&Transforms[FrameIndex * BoneNames.Num()], BoneNames.Num());
}

TConstArrayView<FTransform> FAnimGenOfflineFrameData::GetTransformsForFrame(int32 FrameIndex) const
{
	checkf(FrameIndex >= 0 && FrameIndex < NumFrames, TEXT("FrameIndex %d out of range [0, %d)"), FrameIndex, NumFrames);
	return TConstArrayView<FTransform>(&Transforms[FrameIndex * BoneNames.Num()], BoneNames.Num());
}

const FTransform& FAnimGenOfflineFrameData::GetTransformForBone(int32 FrameIndex, int32 BoneIndex) const
{
	checkf(FrameIndex >= 0 && FrameIndex < NumFrames, TEXT("FrameIndex %d out of range [0, %d)"), FrameIndex, NumFrames);
	checkf(BoneNames.IsValidIndex(BoneIndex), TEXT("BoneIndex %d out of range [0, %d)"), BoneIndex, BoneNames.Num());
	return Transforms[FrameIndex * BoneNames.Num() + BoneIndex];
}

void FAnimGenOfflineFrameData::SetBoneTransform(int32 FrameIndex, int32 BoneIndex, const FTransform& BoneTransform)
{
	checkf(FrameIndex >= 0 && FrameIndex < NumFrames, TEXT("FrameIndex %d out of range [0, %d)"), FrameIndex, NumFrames);
	checkf(BoneNames.IsValidIndex(BoneIndex), TEXT("BoneIndex %d out of range [0, %d)"), BoneIndex, BoneNames.Num());
	Transforms[FrameIndex * BoneNames.Num() + BoneIndex] = BoneTransform;
}

const TArray<FTransform>& FAnimGenOfflineFrameData::GetTrajectoryTransforms() const
{
	return TrajectoryTransforms;
}

void FAnimGenOfflineFrameData::SetTrajectoryTransforms(const TArray<FTransform>& InTransforms)
{
	check(InTransforms.Num() == GetNumFrames());
	TrajectoryTransforms = InTransforms;
}

void FAnimGenOfflineFrameData::SetTrajectoryDrivesActor(bool bInTrajectoryDrivesActor)
{
	bTrajectoryDrivesActor = bInTrajectoryDrivesActor;
}

bool FAnimGenOfflineFrameData::ShouldTrajectoryDriveActor() const
{
	return bTrajectoryDrivesActor;
}

void FAnimGenOfflineFrameData::ZeroRootTransforms()
{
	if (!IsValid())
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "FAnimGenOfflineFrameData::ZeroRootTransforms() - Frame data is not valid.");
		return;
	}

	// Reset the root transform for all frames.
	const int32 RootBoneIndex = FindRootBoneIndex();
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		SetBoneTransform(FrameIndex, RootBoneIndex, FTransform::Identity);
	}
}

void FAnimGenOfflineFrameData::TransformToStartAtOrigin()
{
	if (!IsValid())
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "FAnimGenOfflineFrameData::TransformToStartAtOrigin() - Frame data is not valid.");
		return;
	}

	const int32 RootBoneIndex = FindRootBoneIndex();
	const FVector FirstFramePosition = GetTransformForBone(0, RootBoneIndex).GetTranslation();

	// Now remove the initial root transform from all other frames.
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		FTransform NewRootTransform = GetTransformForBone(FrameIndex, RootBoneIndex);
		NewRootTransform.SetTranslation(NewRootTransform.GetTranslation() - FirstFramePosition);
		SetBoneTransform(FrameIndex, RootBoneIndex, NewRootTransform);
	}
}

void FAnimGenOfflineFrameData::TransformRootFrames(const FTransform& Transform)
{
	if (!IsValid())
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "FAnimGenOfflineFrameData::TransformRootFrames() - Frame data is not valid.");
		return;
	}

	const int32 RootBoneIndex = FindRootBoneIndex();
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		FTransform CurTransform = GetTransformForBone(FrameIndex, RootBoneIndex);
		SetBoneTransform(FrameIndex, RootBoneIndex, CurTransform * Transform);
	}
}

void FAnimGenOfflineFrameData::TransformRootFrames(const TArray<FTransform>& InTransforms)
{
	if (!IsValid())
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "FAnimGenOfflineFrameData::TransformRootFrames() - Frame data is not valid.");
		return;
	}

	if (InTransforms.Num() != NumFrames)
	{
		UE_LOGFMT(LogAnimGenOffline, Warning,
			"FAnimGenOfflineFrameData::TransformRootFrames() - Transforms array expected to be {ExpectedFrames} frames but is {ActualFrames} frames.", NumFrames,
			InTransforms.Num());
		return;
	}

	const int32 RootBoneIndex = FindRootBoneIndex();
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		FTransform CurTransform = GetTransformForBone(FrameIndex, RootBoneIndex);
		SetBoneTransform(FrameIndex, RootBoneIndex, CurTransform * InTransforms[FrameIndex]);
	}
}

int32 FAnimGenOfflineFrameData::FindRootBoneIndex() const
{
	check(IsValid());

	static const FName RootBoneName("root");
	const int32 RootBoneIndex = BoneNames.Find(RootBoneName);
	if (RootBoneIndex == INDEX_NONE)
	{
		return 0;
	}

	return RootBoneIndex;
}

void FAnimGenOfflineFrameData::MakeRootFramesRelativeToTrajectory()
{
	if (!IsValid())
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "FAnimGenOfflineFrameData::MakeRootFramesRelativeToTrajectory() - Frame data is not valid.");
		return;
	}

	// As documented in the header: if no trajectory has been set we silently do nothing.
	if (TrajectoryTransforms.IsEmpty())
	{
		return;
	}
	check(NumFrames <= TrajectoryTransforms.Num());

	const int32 RootBoneIndex = FindRootBoneIndex();
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		FTransform NewRootTransform = GetTransformForBone(FrameIndex, RootBoneIndex);
		NewRootTransform = NewRootTransform.GetRelativeTransform(TrajectoryTransforms[FrameIndex]);
		SetBoneTransform(FrameIndex, RootBoneIndex, NewRootTransform);
	}
}

#if WITH_EDITOR
void FAnimGenOfflineFrameData::ToAnimSequence(USkeletalMesh* SkeletalMesh, UAnimSequence& OutAnimSequence, bool bLastFrameIsClosingKey) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(AnimGenOffline_ToAnimSequence);
	UE::AnimGenOffline::FAnimGenOfflineGenerationTiming Timing(TEXT("AnimGenOffline_ToAnimSequence"), GetNumFrames(), GetNumBones());

	check(IsInGameThread());
	TGuardValue<ITransaction*> TransactionGuard(GUndo, nullptr);
	if (!SkeletalMesh)
	{
		UE_LOGFMT(LogAnimGenOffline, Error, "FAnimGenOfflineFrameData::ToAnimSequence() - SkeletalMesh is null.");
		return;
	}

	constexpr bool bShouldTransact = false;

	USkeleton* TargetSkeleton = SkeletalMesh->GetSkeleton();
	const bool bSkeletonChanged = (OutAnimSequence.GetSkeleton() != TargetSkeleton);
	OutAnimSequence.SetSkeleton(TargetSkeleton);
	OutAnimSequence.SetPreviewMesh(SkeletalMesh, false);
	Timing.RecordStage(TEXT("SetSkeletonAndPreviewMesh"));

	// Keep reset and population nontransactional so callers cannot record bone track actions in their undo transaction.
	IAnimationDataController& Controller = OutAnimSequence.GetController();
	Controller.OpenBracket(LOCTEXT("ToAnimSequence", "Converting frame data to anim sequence"), bShouldTransact);
	OutAnimSequence.ResetAnimation();
	Timing.RecordStage(TEXT("ResetAnimation"));
	OutAnimSequence.bEnableRootMotion = true;
	Controller.InitializeModel();
	Timing.RecordStage(TEXT("InitializeModel"));
	if (bSkeletonChanged)
	{
		// Rebuild the data model's FK rig hierarchy for the new skeleton,
		// otherwise AddBoneCurve fails for bones missing from the old hierarchy.
		Controller.UpdateWithSkeleton(TargetSkeleton, bShouldTransact);
		Timing.RecordStage(TEXT("UpdateWithSourceSkeleton"));
	}
	Controller.SetFrameRate(GetFrameRate(), bShouldTransact);

	// A closing key ends the last frame of the sequence, so the sequence is one frame shorter than the frames it is built from.
	const bool bHasClosingKey = bLastFrameIsClosingKey && IsValid() && GetNumFrames() > 1;
	Controller.SetNumberOfFrames(bHasClosingKey ? GetNumFrames() - 1 : GetNumFrames(), bShouldTransact);
	Timing.RecordStage(TEXT("SetFrameRateAndLength"));

	TArray<FVector> BonePositions;
	TArray<FQuat> BoneRotations;
	TArray<FVector> BoneScales;

	const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetRefSkeleton();
	if (!IsValid())
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "FAnimGenOfflineFrameData::ToAnimSequence() - Frame data is not valid, outputting ref pose as anim.");

		BonePositions.SetNum(1);
		BoneRotations.SetNum(1);
		BoneScales.SetNum(1);

		const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
		for (int32 BoneIndex = 0; BoneIndex < RefPose.Num(); ++BoneIndex)
		{
			const FTransform& BoneTransform = RefPose[BoneIndex];

			BonePositions[0] = BoneTransform.GetTranslation();
			BoneRotations[0] = BoneTransform.GetRotation();
			BoneScales[0] = BoneTransform.GetScale3D();

			const FName BoneName = RefSkeleton.GetBoneName(BoneIndex);
			Controller.AddBoneCurve(BoneName, bShouldTransact);
			Controller.SetBoneTrackKeys(BoneName, BonePositions, BoneRotations, BoneScales, bShouldTransact);
		}
	}
	else
	{
		const int32 NumBones = GetNumBones();
		BonePositions.SetNum(NumFrames);
		BoneRotations.SetNum(NumFrames);
		BoneScales.SetNum(NumFrames);

		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			FQuat PrevRotation = FQuat::Identity;
			for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
			{
				// Keep adjacent quaternion keys on the same hemisphere.
				const FTransform& BoneTransform = GetTransformForBone(FrameIndex, BoneIndex);
				FQuat NewRotation = BoneTransform.GetRotation();
				if (FrameIndex != 0)
				{
					NewRotation.EnforceShortestArcWith(PrevRotation);
				}

				BonePositions[FrameIndex] = BoneTransform.GetTranslation();
				BoneRotations[FrameIndex] = NewRotation;
				BoneScales[FrameIndex] = BoneTransform.GetScale3D();

				PrevRotation = NewRotation;
			}

			const FName BoneName = GetBoneName(BoneIndex);
			Controller.AddBoneCurve(BoneName, bShouldTransact);
			Controller.SetBoneTrackKeys(BoneName, BonePositions, BoneRotations, BoneScales, bShouldTransact);
		}
	}

	Timing.RecordStage(TEXT("BuildAndWriteBoneTracks"));
	Controller.NotifyPopulated();
	Timing.RecordStage(TEXT("NotifyPopulated"));
	Controller.CloseBracket(bShouldTransact);
	Timing.RecordStage(TEXT("CloseBracket"));
	OutAnimSequence.RefreshCacheData();
	Timing.RecordStage(TEXT("RefreshCacheData"));
	OutAnimSequence.CacheDerivedDataForCurrentPlatform();
	Timing.RecordStage(TEXT("CacheDerivedData"));
}

void FAnimGenOfflineFrameData::InitFromAnimSequence(const UAnimSequence* Sequence, FFrameRate SampleRate)
{
	// Reset current state.
	Transforms.Reset();
	TrajectoryTransforms.Reset();
	bTrajectoryDrivesActor = false;
	BoneNames.Reset();
	NumFrames = 0;
	FrameRate = FFrameRate();

	if (!Sequence)
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "FAnimGenOfflineFrameData::InitFromAnimSequence() - Sequence is null.");
		return;
	}

	USkeleton* Skeleton = Sequence->GetSkeleton();
	if (!Skeleton)
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "FAnimGenOfflineFrameData::InitFromAnimSequence() - Sequence has no skeleton.");
		return;
	}

	if (!SampleRate.IsValid() || SampleRate.AsDecimal() <= 0.0)
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "FAnimGenOfflineFrameData::InitFromAnimSequence() - Invalid sample rate.");
		return;
	}

	// Get bone names from the reference skeleton.
	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
	const int32 NumSkeletonBones = RefSkeleton.GetNum();
	if (NumSkeletonBones == 0)
	{
		UE_LOGFMT(LogAnimGenOffline, Warning, "FAnimGenOfflineFrameData::InitFromAnimSequence() - Skeleton has no bones.");
		return;
	}

	BoneNames.Reserve(NumSkeletonBones);
	for (int32 BoneIndex = 0; BoneIndex < NumSkeletonBones; ++BoneIndex)
	{
		BoneNames.Add(RefSkeleton.GetBoneName(BoneIndex));
	}

	// Samples start at zero and occur at fixed intervals.
	// The last sample reaches the endpoint only when the length is an exact interval multiple.
	const double SequenceLength = Sequence->GetPlayLength();
	const double FrameDuration = SampleRate.AsInterval();
	NumFrames = FMath::Max(1, FMath::FloorToInt32(SequenceLength / FrameDuration) + 1);
	FrameRate = SampleRate;

	// Pre-allocate transforms array.
	const int32 TotalTransforms = NumFrames * NumSkeletonBones;
	Transforms.SetNum(TotalTransforms);

	// Set up the bone container for pose extraction.
	TArray<uint16> BoneIndices;
	BoneIndices.SetNumUninitialized(NumSkeletonBones);
	for (int32 BoneIndex = 0; BoneIndex < NumSkeletonBones; ++BoneIndex)
	{
		BoneIndices[BoneIndex] = static_cast<uint16>(BoneIndex);
	}

	FMemMark Mark(FMemStack::Get());

	FBoneContainer BoneContainer;
	BoneContainer.SetUseRAWData(true);
	BoneContainer.InitializeTo(BoneIndices, UE::Anim::FCurveFilterSettings(), *Skeleton);

	// Create pose structures (reused across frames).
	FCompactPose CompactPose;
	FBlendedCurve BlendedCurve;
	UE::Anim::FStackAttributeContainer TempAttributes;
	CompactPose.SetBoneContainer(&BoneContainer);
	BlendedCurve.InitFrom(BoneContainer);
	FAnimationPoseData AnimationPoseData(CompactPose, BlendedCurve, TempAttributes);

	// Sample the animation at each frame time.
	for (int32 FrameIndex = 0; FrameIndex < NumFrames; ++FrameIndex)
	{
		const double CurrentTime = FMath::Min(FrameIndex * FrameDuration, SequenceLength);

		// Extract the pose at this time.
		FAnimExtractContext ExtractionContext(CurrentTime);
		ExtractionContext.bExtractRootMotion = false;
		Sequence->GetAnimationPose(AnimationPoseData, ExtractionContext);

		// Store the local space transforms for each bone.
		const int32 BaseTransformIndex = FrameIndex * NumSkeletonBones;
		for (int32 BoneIndex = 0; BoneIndex < NumSkeletonBones; ++BoneIndex)
		{
			const FCompactPoseBoneIndex CompactIndex = BoneContainer.MakeCompactPoseIndex(FMeshPoseBoneIndex(BoneIndex));
			Transforms[BaseTransformIndex + BoneIndex] = CompactPose[CompactIndex];
		}
	}
}
#endif // WITH_EDITOR

#undef LOCTEXT_NAMESPACE
