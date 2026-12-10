// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RelativeIKOp.h"

#include "BonePose.h"
#include "IKRigDebugRendering.h"
#include "PhysicsBodyHelpers.h"
#include "RelativeBodyAnimNotifies.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "Retargeter/IKRetargetProcessor.h"
#include "Retargeter/RetargetOps/RunIKRigOp.h"
#include "UObject/Package.h"

#if WITH_EDITOR
#include "PrimitiveDrawingUtils.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(RelativeIKOp)

#define LOCTEXT_NAMESPACE "RelativeIKOp"

template<int P>
double RationalSmoothStepdown(double Distance, double DistThreshold, double DistHalfPointLambda)
{
	constexpr double kEps = UE_DOUBLE_SMALL_NUMBER;
	
	double x = FMath::Clamp(Distance / DistThreshold, 0., 1.);
	double a = FMath::Clamp(DistHalfPointLambda, kEps, 1.-kEps);
	const double ax = (1.0-a)*x;
	const double iax = a*(1.0-x);
	
	double r1 = ax;
	double r2 = iax;
	if constexpr (P > 1) 
	{
		for (int i = 0; i < P - 1; ++i)
		{
			r1 *= ax;
			r2 *= iax;
		}
	}
	return (r2) / (r1 + r2);
}

template double RationalSmoothStepdown<1>(double, double, double);
template double RationalSmoothStepdown<2>(double, double, double);
template double RationalSmoothStepdown<3>(double, double, double);
template double RationalSmoothStepdown<4>(double, double, double);
template double RationalSmoothStepdown<5>(double, double, double);

// --- FRelativeIKTargetContainer Implementation ---

void FRelativeIKTargetContainer::Reset(int NumNodes)
{
	Targets.Reset(NumNodes);
	TargetNodeBones.Reset(NumNodes);
	TargetNodeIndices.Reset(NumNodes);
	TargetEdgeNodeEffectIndices.Reset(NumNodes);
}

void FRelativeIKTargetContainer::AddTarget(int NodeIdx, FName BoneName, FIKRigGoal* IKGoal)
{
	// NOTE: We assume sorted/unique add (nodes in order!)
	bool bValidNodeOrder = TargetNodeIndices.IsEmpty() || NodeIdx > TargetNodeIndices.Last(); 
	ensure(NodeIdx >= 0 && bValidNodeOrder);
	
	TargetNodeIndices.Add(NodeIdx);
	TargetNodeBones.Add(BoneName);
	TargetEdgeNodeEffectIndices.Add({});
	Targets.Add({IKGoal});
}

void FRelativeIKTargetContainer::AddTargetEffectEdgeNode(int32 TargetIdx, int32 EdgeNodeIdx)
{
	// TODO: Dedup checks?
	// ensure(TargetEdgeNodeEffectIndices.IsValidIndex(EdgeNodeIdx));
	TargetEdgeNodeEffectIndices[TargetIdx].Add(EdgeNodeIdx);
}

int32 FRelativeIKTargetContainer::FindTargetIndex(int32 NodeIdx) const
{
	// TODO: Use sorted or heap to pull out w/ binsearch/heapsearch
	return TargetNodeIndices.Find(NodeIdx);
}

int32 FRelativeIKTargetContainer::FindTargetByBone(FName BoneName) const
{
	return TargetNodeBones.Find(BoneName);
}

int32 FRelativeIKTargetContainer::GetNodeIndex(int32 TargetIdx) const
{
	ensure(TargetNodeIndices.IsValidIndex(TargetIdx));
	return TargetNodeIndices[TargetIdx];
}

TArrayView<const int32> FRelativeIKTargetContainer::GetEffectIndices(int32 TargetIdx) const
{
	ensure(TargetEdgeNodeEffectIndices.IsValidIndex(TargetIdx));
	int32 Count = TargetEdgeNodeEffectIndices[TargetIdx].Num();
	const int32* StartPtr = TargetEdgeNodeEffectIndices[TargetIdx].GetData();
	return TArrayView{StartPtr, Count};
}

// --- FRelativeIKCacheNotifyData Implementation ---
// TODO: Remove once we've fully integrated anim attributes

void FRelativeIKCacheNotifyData::AnimGraphPreUpdate(USkeletalMeshComponent& SourceMeshComponent, USkeletalMeshComponent& TargetMeshComponent)
{
	const FAnimMontageInstance* PrevMontageInstance = MontageInstance;
	MontageInstance = nullptr;

	UAnimInstance* SourceAnimInstance = SourceMeshComponent.GetAnimInstance();
	if (!SourceAnimInstance)
	{
		return;
	}
	
	MontageInstance = SourceAnimInstance->GetActiveMontageInstance();
	if (MontageInstance)
	{
		// Early-out for montages
		if (MontageInstance == PrevMontageInstance)
		{
			PreUpdateMontagePlayhead();
			return;
		}
		
		SetupRelativeIKNotifyInfoMontage();
		return;
	}

	UpdateRelativeIKNotifyInfoAnimSeq(SourceAnimInstance);
}

void FRelativeIKCacheNotifyData::PreUpdateMontagePlayhead()
{
	if (!MontageInstance)
	{
		UpdateAnimPlayhead(-1.0f);
		return;
	}
	
	float MontageTime = MontageInstance->GetPosition();
	if (MontageTime < SegmentStartTime || MontageTime > SegmentEndTime)
	{
		UpdateAnimPlayhead(-1.0f);
		return;
	}
	
	UpdateAnimPlayhead(MontageTime - SegmentStartTime);
}

void FRelativeIKCacheNotifyData::SetupRelativeIKNotifyInfoMontage()
{
	ResetCacheNotifyInfo();
	
	CacheSourceAnimSequence = nullptr;
	UAnimMontage* Montage = MontageInstance->Montage;
	if (!Montage)
	{
		return;
	}
	
	for (const FSlotAnimationTrack& SlotTrack : Montage->SlotAnimTracks)
	{
		for (const FAnimSegment& Segment : SlotTrack.AnimTrack.AnimSegments)
		{
			const TObjectPtr<UAnimSequenceBase>& SeqRef = Segment.GetAnimReference();
			UAnimSequence* AnimSeq = Cast<UAnimSequence>(SeqRef.Get());
			if (!AnimSeq)
			{
				continue;
			}

			// TODO: This loop only really works w/ at most one of each notify
			for (const FAnimNotifyEvent& NotifyEvent : SeqRef->Notifies)
			{
				const TObjectPtr<UAnimNotify>& Notify = NotifyEvent.Notify;
				if (Cast<URelativeBodyBakeAnimNotify>(Notify) || Cast<URelativePropsBakeAnimNotify>(Notify))
				{
					UpdateAnimSeqData(AnimSeq);
					
					// Have to cache these for quick updating montage frame-time
					SegmentStartTime = Segment.AnimStartTime;
					SegmentEndTime = Segment.AnimEndTime;
					PreUpdateMontagePlayhead();
					return;
				}
			}
		}
	}
}

void FRelativeIKCacheNotifyData::UpdateRelativeIKNotifyInfoAnimSeq(UAnimInstance* SourceAnimInstance)
{
	// Get source tick records
	TMap<FName, FAnimGroupInstance> SyncGroupTickRecords = SourceAnimInstance->GetSyncGroupMapRead();
	TArray<FAnimTickRecord> UngroupedTickRecords = SourceAnimInstance->GetUngroupedActivePlayersRead();

	// Check for active players with baked notify data, keep hightest blend amount
	float MaxBlend = -1.0f;
	const FAnimTickRecord* MaxNotifyRecord = nullptr;
	auto ProcessTickRecords = [&MaxBlend,&MaxNotifyRecord](const TArray<FAnimTickRecord>& ActivePlayers)
		{
			for (const FAnimTickRecord& ActivePlayer : ActivePlayers)
			{
				if ( ActivePlayer.EffectiveBlendWeight <= MaxBlend )
				{
					continue;
				}
				if (UAnimSequence* Sequence = Cast<UAnimSequence>(ActivePlayer.SourceAsset))
				{
					// Used to determine which notifies should we considered "active".
					// check(ActivePlayer.DeltaTimeRecord->IsPreviousValid())
					for (const FAnimNotifyEvent& NotifyEvent : Sequence->Notifies)
					{
						if (URelativeBodyBakeAnimNotify* BakedNotifyInfo = Cast<URelativeBodyBakeAnimNotify>(NotifyEvent.Notify))
						{
							MaxBlend = ActivePlayer.EffectiveBlendWeight;
							MaxNotifyRecord = &ActivePlayer;
						}
						else if (URelativePropsBakeAnimNotify* PropInfo = Cast<URelativePropsBakeAnimNotify>(NotifyEvent.Notify))
						{
							MaxBlend = ActivePlayer.EffectiveBlendWeight;
							MaxNotifyRecord = &ActivePlayer;
						}
					}
				}
			}
		};
	
	// Find all the anim sequences (with sync groups) we updated this tick.
	for (const TTuple<FName, FAnimGroupInstance>& SyncGroupPair : SyncGroupTickRecords)
	{
		ProcessTickRecords(SyncGroupPair.Value.ActivePlayers);
	}
	
	// Find all the anim sequences (no sync groups) we updated this tick.
	ProcessTickRecords(UngroupedTickRecords);
	
	float FrameTime = 0.0f;
	UAnimSequence* AnimSeq = nullptr;
	if (MaxNotifyRecord)
	{
		if (MaxNotifyRecord->DeltaTimeRecord->IsPreviousValid())
		{
			FrameTime = MaxNotifyRecord->DeltaTimeRecord->GetPrevious() + MaxNotifyRecord->DeltaTimeRecord->Delta;
		}
		else
		{
			FrameTime = MaxNotifyRecord->DeltaTimeRecord->Delta;
		}
		AnimSeq = Cast<UAnimSequence>(MaxNotifyRecord->SourceAsset);
	}

	UpdateAnimPlayhead(FrameTime);
	UpdateAnimSeqData(AnimSeq);
}

void FRelativeIKCacheNotifyData::UpdateAnimPlayhead(float FrameTime)
{
	AnimSeqPlayHead = FrameTime;
}

void FRelativeIKCacheNotifyData::UpdateAnimSeqData(UAnimSequence* Sequence)
{
	if (Sequence == CacheSourceAnimSequence)
	{
		return;
	}

	ResetCacheNotifyInfo();
	CacheSourceAnimSequence = Sequence;
	
	if (!Sequence)
	{
		return;
	}

	// TODO: This loop only really works w/ at most one of each notify
	for (const FAnimNotifyEvent& NotifyEvent : CacheSourceAnimSequence->Notifies)
	{
		if (URelativeBodyBakeAnimNotify* BakedNotifyInfo = Cast<URelativeBodyBakeAnimNotify>(NotifyEvent.Notify))
		{
			UpdateCacheNotifyInfo(BakedNotifyInfo);
		}
		else if (URelativePropsBakeAnimNotify* PropInfo = Cast<URelativePropsBakeAnimNotify>(NotifyEvent.Notify))
		{
			UpdateCachePropNotifyInfo(PropInfo);
		}
	}
	
	// Set UID to Package+FName hash (index) of animseq
	CachedUID = HashCombine(
		GetTypeHash(Sequence->GetPackage()->GetFName()),
		GetTypeHash(Sequence->GetFName()));
}

void FRelativeIKCacheNotifyData::ResetCacheNotifyInfo()
{
	CachedUID = 0;
	SegmentStartTime = -1.0f;
	SegmentEndTime = -1.0f;
	CachedNotifyInfo = nullptr;
	CachedPropNotifyInfo = nullptr;
}

void FRelativeIKCacheNotifyData::UpdateCacheNotifyInfo(URelativeBodyBakeAnimNotify* NotifyInfo)
{
	if (NotifyInfo->OffsetTransformsForBones.IsEmpty())
	{
		return;
	}

	if (!CachedNotifyInfo)
	{
		CachedNotifyInfo = NotifyInfo;
	}
	else
	{
		return;
	}
	
	MeshSampleRate = 30.0f;
	if (CachedNotifyInfo->BodyPairsSampleTime.Num() >= 2)
	{
		const float DeltaT = CachedNotifyInfo->BodyPairsSampleTime[1] - CachedNotifyInfo->BodyPairsSampleTime[0];
		MeshSampleRate = FMath::RoundToFloat(1.0f / DeltaT);
	}
}

void FRelativeIKCacheNotifyData::UpdateCachePropNotifyInfo(URelativePropsBakeAnimNotify* NotifyInfo)
{
	if (NotifyInfo->bPropsPairsIsParentDominates.IsEmpty())
	{
		return;
	}
	
	if (!CachedPropNotifyInfo)
	{
		CachedPropNotifyInfo = NotifyInfo;
	}
	else
	{
		return;
	}

	PropSampleRate = 30.0f;
	if (CachedPropNotifyInfo->PropsPairsSampleTime.Num() >= 2)
	{
		const float DeltaT = CachedPropNotifyInfo->PropsPairsSampleTime[1] - CachedPropNotifyInfo->PropsPairsSampleTime[0];
		PropSampleRate = FMath::RoundToFloat(1.0f / DeltaT);
	}
}

void FRelativeIKCacheNotifyData::SampleCompSpacePose(TArray<FTransform>& OutPose, const FBoneContainer& BoneContainer, const FReferenceSkeleton& RefSkel, double Time)
{
	FCompactPose CompactPose;
	FBlendedCurve Curves;
	UE::Anim::FStackAttributeContainer Attributes;
	FAnimationPoseData PoseData(CompactPose, Curves, Attributes);
	CompactPose.SetBoneContainer(&BoneContainer);
	Curves.InitFrom(BoneContainer);

	CacheSourceAnimSequence->GetAnimationPose(PoseData, FAnimExtractContext(Time, false));
	PoseData.GetPose().CopyBonesTo(OutPose);

	// Local → component space, parents guaranteed before children
	for (int32 BoneIdx = 0; BoneIdx < OutPose.Num(); ++BoneIdx)
	{
		const int32 ParentIdx = RefSkel.GetParentIndex(BoneIdx);
		if (ParentIdx != INDEX_NONE)
		{
			OutPose[BoneIdx] = OutPose[BoneIdx] * OutPose[ParentIdx];
		}
	}
}

void FRelativeIKCacheNotifyData::ComputePairBoneSpeeds(TArray<double>& OutFrameSpeeds, float Time, float SampleRate, int32 NumSamples, const TArray<FName>& PairBones)
{
	int32 NumBodyPairs = PairBones.Num();
	OutFrameSpeeds.SetNumZeroed(NumBodyPairs);

	if (!CacheSourceAnimSequence || PairBones.IsEmpty() || NumSamples <= 0)
	{
		return;
	}

	const USkeleton* Skel = CacheSourceAnimSequence->GetSkeleton();
	if (!Skel)
	{
		return;
	}

	const FReferenceSkeleton& RefSkel = Skel->GetReferenceSkeleton();
	const int32 NumBones = RefSkel.GetNum();
	const float SeqLength = CacheSourceAnimSequence->GetPlayLength();
	
	const float dt = 1.0f / SampleRate;
	const float TimeA = FMath::Clamp(Time - dt, 0.f, SeqLength);
	const float TimeB = FMath::Clamp(Time + dt, 0.f, SeqLength);
	const float ActualDt = FMath::Max(TimeB - TimeA, UE_SMALL_NUMBER);

	// Same BoneContainer setup as PreviewPropOp
	TArray<FBoneIndexType> BoneIndices;
	BoneIndices.Reserve(NumBones);
	for (FBoneIndexType BoneIdx = 0; BoneIdx < NumBones; ++BoneIdx)
	{
		BoneIndices.Add(BoneIdx);
	}

	FBoneContainer BoneContainer;
	BoneContainer.InitializeTo(BoneIndices, UE::Anim::FCurveFilterSettings(UE::Anim::ECurveFilterMode::DisallowAll), *Skel);
	BoneContainer.SetUseRAWData(false);

	TArray<FTransform> PoseA;
	TArray<FTransform> PoseB;
	SampleCompSpacePose(PoseA, BoneContainer, RefSkel, TimeA);
	SampleCompSpacePose(PoseB, BoneContainer, RefSkel, TimeB);

	// Central-difference speed per node-edge
	for (int32 Idx = 0; Idx < PairBones.Num(); ++Idx)
	{
		const int32 BoneIdx = RefSkel.FindBoneIndex(PairBones[Idx]);
		if (!PoseA.IsValidIndex(BoneIdx))
		{
			continue;
		}
		
		const FVector PosA = PoseA[BoneIdx].GetLocation();
		const FVector PosB = PoseB[BoneIdx].GetLocation();
		
		OutFrameSpeeds[Idx] = (PosB - PosA).Length() / ActualDt;
	}
}

TConstArrayView<FVector3f> FRelativeIKCacheNotifyData::ApplyTemporalSmoothing(float Time, float SampleRate, int32 SmoothRadius, int32 NumSamples, int32 NumBodies, const TArray<FVector3f>& PairLocalVerts, const TArray<double>& PairBoneSpeeds)
{
	if (NumSamples <= 0)
	{
		return {};
	}
	
	int32 SampleIdx = FMath::Clamp(static_cast<int32>(Time * SampleRate), 0, NumSamples-1);
	
	// Adaptive smoothing is enabled
	if (!PairBoneSpeeds.IsEmpty())
	{
		// TODO: Pretty dumb first-pass for adaptive smoothing (tune params, or improve in general)
		// Should at least have pretty wide smoothing kernel on low-end
		SmoothedPoints.SetNumUninitialized(NumBodies);
		for (int BodyIdx = 0; BodyIdx < NumBodies; ++BodyIdx)
		{
			const int32 RadMax = 40;
			const double VScale = 4.0;
			double VRat = PairBoneSpeeds[BodyIdx] / VScale; 
			
			int32 Rad = static_cast<int32>(RadMax / (1.0 + VRat) + 0.5);
			Rad = FMath::Clamp(Rad, 1, RadMax);
			const int32 MinSmoothIdx = FMath::Max(SampleIdx - Rad, 0);
			const int32 MaxSmoothIdx = FMath::Min(SampleIdx + Rad,NumSamples-1) ;
			
			SmoothedPoints[BodyIdx] = FVector3f::Zero();
			float SumWeight = 0.0f;
			for (int32 FrameIdx = MinSmoothIdx; FrameIdx <= MaxSmoothIdx; ++FrameIdx)
			{
				// Finite support Gaussian smoothing (could approximate w/ triangle or bake out smoothed data)
				const float Sigma = 0.25f * static_cast<float>(Rad);
				const float SmoothDist = static_cast<float>(FrameIdx) - Time * SampleRate;
				const float SmoothWeight = FMath::Exp(-0.5f*(SmoothDist*SmoothDist) / (Sigma*Sigma));
				SmoothedPoints[BodyIdx] += SmoothWeight * PairLocalVerts[NumBodies * FrameIdx + BodyIdx];
				SumWeight += SmoothWeight;
			}
			SmoothedPoints[BodyIdx] /= SumWeight;
		}
		return SmoothedPoints;
	}

	// Testing temporal smoothing of local points
	const int32 MinSmoothIdx = FMath::Max(SampleIdx - SmoothRadius, 0);
	const int32 MaxSmoothIdx = FMath::Min(SampleIdx + SmoothRadius,NumSamples-1) ;
	
	if (SmoothRadius <= 0)
	{
		int32 SampleIdx2 = FMath::Clamp(SampleIdx+1, 0, NumSamples-1);
		if (SampleIdx == SampleIdx2)
		{
			return {PairLocalVerts.GetData() + NumBodies * SampleIdx, NumBodies};
		}
		
		float lambda = static_cast<float>(SampleIdx2) - Time * SampleRate;
		SmoothedPoints.SetNumUninitialized(NumBodies);
		for (int BodyIdx = 0; BodyIdx < NumBodies; ++BodyIdx)
		{
			SmoothedPoints[BodyIdx] = lambda * PairLocalVerts[NumBodies * SampleIdx + BodyIdx] + (1.f-lambda) * PairLocalVerts[NumBodies * SampleIdx2 + BodyIdx];
		}
		return SmoothedPoints;
	}
	
	SmoothedPoints.SetNumUninitialized(NumBodies);
	for (int BodyIdx = 0; BodyIdx < NumBodies; ++BodyIdx)
	{
		SmoothedPoints[BodyIdx] = FVector3f::Zero();
		float SumWeight = 0.0f;
		for (int32 FrameIdx = MinSmoothIdx; FrameIdx <= MaxSmoothIdx; ++FrameIdx)
		{
			// Finite support Gaussian smoothing (could approximate w/ triangle or bake out smoothed data)
			const float Sigma = 0.25f * static_cast<float>(SmoothRadius);
			const float SmoothDist = static_cast<float>(FrameIdx) - Time * SampleRate;
			const float SmoothWeight = FMath::Exp(-0.5f*(SmoothDist*SmoothDist) / (Sigma*Sigma));
			SmoothedPoints[BodyIdx] += SmoothWeight * PairLocalVerts[NumBodies * FrameIdx + BodyIdx];
			SumWeight += SmoothWeight;
		}
		SmoothedPoints[BodyIdx] /= SumWeight;
	}
	return SmoothedPoints;
}


// --- FIKRetargetRelativeIKOpSettings Implementations ---

const UClass* FIKRetargetRelativeIKOpSettings::GetControllerType() const
{
	return UIKRetargetRelativeIKController::StaticClass();
}

void FIKRetargetRelativeIKOpSettings::CopySettingsAtRuntime(const FIKRetargetOpSettingsBase* InSettingsToCopyFrom)
{
	static TArray<FName> PropertiesToIgnore = {};
	FIKRetargetOpBase::CopyStructProperties(
		FIKRetargetRelativeIKOpSettings::StaticStruct(),
		InSettingsToCopyFrom,
		this,
		PropertiesToIgnore);
}

// --- FIKRetargetRelativeIKOp Implementations ---

bool FIKRetargetRelativeIKOp::Initialize(
	const FIKRetargetProcessor& InProcessor,
	const FRetargetSkeleton& InSourceSkeleton,
	const FTargetSkeleton& InTargetSkeleton,
	const FIKRetargetOpBase* InParentOp,
	FIKRigLogger& InLog)
{
	bIsInitialized = false;

	// this op requires a parent to supply an IK Rig
	if (!ensure(InParentOp))
	{
		return false;
	}

	// validate that an IK rig has been assigned
	const FIKRetargetRunIKRigOp* ParentRigOp = reinterpret_cast<const FIKRetargetRunIKRigOp*>(InParentOp);
	if (!ParentRigOp || ParentRigOp->Settings.IKRigAsset == nullptr)
	{
		InLog.LogWarning( FText::Format(
		LOCTEXT("MissingIKRig", "{0}, is missing an IK rig. No goals can be updated. "), FText::FromName(GetName())));
		return false;
	}
	
	TargetPhysicsAsset = Settings.TargetPhysicsAssetOverride;

	if (!TargetPhysicsAsset)
	{
		InLog.LogWarning( FText::Format(
		LOCTEXT("MissingPhysicsAssets", "{0}: Both Source and Target Physics Assets must be specified. "), FText::FromName(GetName())));
		return false;
	}

	InitializeBoneChainInfo(InProcessor, ParentRigOp);
	InitializeSkelInfo(InSourceSkeleton, InTargetSkeleton);
	
	// Add all pin bones to the source/target skel lookup tables
	InitializePinData(InProcessor);
	
	// TODO: Remove old cache data
	ResetCacheNotifyData();
	
	// TODO: Possibly put this in general reset function
	// Force delta-data reset on reinit
	NodeDeltaData.Reset();
	bPropDampingInitialized = false;
	
	bIsInitialized = true;
	return bIsInitialized;
}

void FIKRetargetRelativeIKOp::Run(
	FIKRetargetProcessor& InProcessor,
	const double InDeltaTime,
	const TArray<FTransform>& InSourceGlobalPose,
	TArray<FTransform>& OutTargetGlobalPose)
{
#if WITH_EDITOR
	ResetDebugInfo();
#endif //WITH_EDITOR
	
	if (InProcessor.IsIKForcedOff())
	{
		return;
	}
	
	if (!bIsInitialized)
	{
		return;
	}
	
	// Initialize pose overlay per-frame
	TargetPoseOverlay.Reset(OutTargetGlobalPose);
	// Clear target container
	RelativeIKTargetContainer.Reset(0);
	
	// TODO: Remove old cache data
	LoadAttribsFromNotifyData();
	if (AttributeFrameData.LocalPairPts.IsEmpty())
	{
		return;
	}
	
	// Reset Frame bone constraints
	FrameBoneConstraints.Reset();
	
	SetupNodeRuntimeData(InProcessor, InSourceGlobalPose, TargetPoseOverlay);
	SetupRelativeIKTargets(InProcessor);
	// TODO: 
	SetupNodeDeltaData(InSourceGlobalPose);
	
	// TODO: Figure out how to move these out of processing functions?
	FDebugRelativeIKDrawInfo LocalDebugInfo;
	TArray<FDebugRelativeTargetPairSpace> LocalTargetPairSpaces;
	
#if WITH_EDITOR
	LocalDebugInfo.SourcePairVerts.Reserve(AttributeGraphData.Edges.Num());
	LocalDebugInfo.TargetPairVerts.Reserve(AttributeGraphData.Edges.Num());
	LocalDebugInfo.TargetGoals.Reserve(RelativeIKTargetContainer.NumTargets());
	LocalDebugInfo.PairRetargetInfo.SetNumZeroed(AttributeGraphData.EdgeNodes.Num());
#endif //WITH_EDITOR
	
	FIKRigGoalContainer& GoalContainer = InProcessor.GetIKRigGoalContainer();
	TArray<FIKRigGoal>& IKGoals = GoalContainer.GetGoalArray();

	// Setup pinned prop bones in target using pin bone settings
	PreupdateTargetPins(InProcessor, InSourceGlobalPose, TargetPoseOverlay);
	
	// Compute retarget local space pairs
	const double SourceScale = InProcessor.GetSourceScaleFactor();
	ComputeFramePairConstraints(SourceScale, InSourceGlobalPose, TargetPoseOverlay, LocalDebugInfo);
	
	if (Settings.bApplyImportanceWeighting)
	{
		AmplifyImportanceWeights();
	}
	
	// // TODO: Potentially move this earlier to actually solve from ik goal locations
	// // Setup up pose overlay for ik goal bones (using blended positions)
	// PreupdateTargetOverlayTransforms(TargetPoseOverlay);
	
	// Setup velocities for solver (prop damping)
	TArray<FVector> Velocity;
	Velocity.SetNumZeroed(NodeRuntimeData.Num());
	for (int32 NodeIdx=0; NodeIdx<NodeRuntimeData.Num(); ++NodeIdx)
	{
		int32 SourceBoneIdx = NodeRuntimeData[NodeIdx].SourceSkelIndex;
		if (!InSourceGlobalPose.IsValidIndex(SourceBoneIdx))
		{
			continue;
		}
		
		const FVector BoneLoc = InSourceGlobalPose[SourceBoneIdx].GetLocation();
		const FVector BoneDelta = BoneLoc - NodeDeltaData[NodeIdx].PrevSourceLocation;
		// Velocity[NodeIdx] = (!FMath::IsNearlyZero(InDeltaTime)) ? BoneDelta / InDeltaTime : FVector::ZeroVector;
		Velocity[NodeIdx] = BoneDelta;
		// Update pos for next frame here
		NodeDeltaData[NodeIdx].PrevSourceLocation = BoneLoc;
	}
	
	// Update ik goals from pose overlay data (pure copy)
	if (!Settings.bDryRun || !Settings.bDebugDraw)
	{
		// Update bone goals to relative IK positions
    	TArray<FRelativeIKSolveResult> SolveResults;
    	SolveCoupledPairConstraints(SolveResults, Velocity, InDeltaTime);
    	ApplyDeltas(TargetPoseOverlay, SolveResults);
    	
    	if (Settings.bEnableIntersectPushOut)
    	{
    		// Apply pushout (stores in pose overlay)
    		IntersectPushOut(TargetPoseOverlay, InProcessor, LocalDebugInfo);
    	}
    	
		UpdateIKGoalTargets(IKGoals, TargetPoseOverlay);
	}

#if WITH_EDITOR
	UpdateDebugInfo(SourceScale, InProcessor, InSourceGlobalPose, TargetPoseOverlay, LocalDebugInfo);
#endif
}

void FIKRetargetRelativeIKOp::RunAfterParent(
	FIKRetargetProcessor& InProcessor,
	const double InDeltaTime,
	const TArray<FTransform>& InSourceGlobalPose,
	TArray<FTransform>& OutTargetGlobalPose)
{
	if (!Settings.bApplyPostSolvePinning)
	{
		return;
	}
	
	for (const FRelativeIKPinBoneData& PinData : PinBoneData)
	{
		FName TargetPinBone = PinData.TargetBone;
		int32 TargetBoneIdx = PinData.TargetBoneIndex;
		
		bool bDryRun = Settings.bDryRun && Settings.bDebugDraw;
		
		int32 TargetIdx = RelativeIKTargetContainer.FindTargetByBone(TargetPinBone);
		if (!bDryRun && TargetIdx != INDEX_NONE)
		{
			int32 NodeIdx = RelativeIKTargetContainer.GetNodeIndex(TargetIdx);
			double AttachScale = NodeDeltaData[NodeIdx].PrevAttachScale;
			FTransform PinTfm = TargetPoseOverlay[TargetBoneIdx];
			PinTfm.SetScale3D(FVector(AttachScale));
			OutTargetGlobalPose[TargetBoneIdx] = PinTfm;
		}
		else
		{
			OutTargetGlobalPose[TargetBoneIdx] = ComputePinBoneTransform(PinData, InProcessor, InSourceGlobalPose, OutTargetGlobalPose);
		}
	}
}

void FIKRetargetRelativeIKOp::AnimGraphPreUpdateMainThread(
	USkeletalMeshComponent& SourceMeshComponent,
	USkeletalMeshComponent& TargetMeshComponent)
{
	// TODO: See if we should disable preupdate calls at the processor level?
	if (!IsEnabled() || !bIsInitialized)
	{
		return;
	}
	
	CacheNotifyData.AnimGraphPreUpdate(SourceMeshComponent, TargetMeshComponent);
}

void FIKRetargetRelativeIKOp::ComputeFramePairConstraints(
	double SourceScale,
	const TArray<FTransform>& SourcePose,
	const FPoseOverlay& OutPoseOverlay,
	FDebugRelativeIKDrawInfo& DebugInfo)
{
	const double InvSourceScale = (Settings.bIgnoreSourceScale) ? 1.0 / SourceScale : 1.0;
	// TODO: Potentially use target effects rather than all pairs to reduce computations
	
	// TODO: Run this at start of Run() instead?
	// Clear all pair data
	FrameBoneConstraints.SetNum(AttributeGraphData.EdgeNodes.Num());
	for (FRelativeIKFrameBoneConstraint& PairData : FrameBoneConstraints)
	{
		PairData.Weight = 0.0;
		PairData.FeasibilityWeight = 0.0;
		PairData.SourceDist = -1.0;
		PairData.bAmplifyCloseWeight = false;
		PairData.WeightVec = FVector::ZeroVector;
		PairData.Radial = FVector::ZeroVector;
		PairData.Offset = FVector::ZeroVector;
	}
	
	int32 NumEdge = AttributeGraphData.Edges.Num();
	for (int32 EdgeIdx = 0; EdgeIdx < NumEdge; ++EdgeIdx)
	{
		int32 NodeIdxA = AttributeGraphData.EdgeNodes[2*EdgeIdx+0].NodeIndex;
		int32 NodeIdxB = AttributeGraphData.EdgeNodes[2*EdgeIdx+1].NodeIndex;
		
		const double AttachScaleA = NodeDeltaData[NodeIdxA].PrevAttachScale;
		const double AttachScaleB = NodeDeltaData[NodeIdxB].PrevAttachScale;
		
		bool bIsFloorConstraint = (AttributeGraphData.Nodes[NodeIdxB].BoneName == FName("Floor"));
		
		// Should never hit this scenario, but early out in case we do
		if (AttributeGraphData.Nodes[NodeIdxA].bIsFixed && AttributeGraphData.Nodes[NodeIdxB].bIsFixed)
		{
			continue;
		}
		
		// TODO: Allow selecting a subset of body pairs in retargeter
		
		int32 SourceBoneIdxA = NodeRuntimeData[NodeIdxA].SourceSkelIndex; 
		int32 SourceBoneIdxB = NodeRuntimeData[NodeIdxB].SourceSkelIndex;
		
		if (SourceBoneIdxA == INDEX_NONE || SourceBoneIdxB == INDEX_NONE)
		{
			continue;
		}
		
		// Get valid transforms for bones (can have "global" bone => identity transform)
		const FTransform SourceBoneTfmA = SourcePose.IsValidIndex(SourceBoneIdxA) ? SourcePose[SourceBoneIdxA] : FTransform::Identity;
		const FTransform SourceBoneTfmB = SourcePose.IsValidIndex(SourceBoneIdxB) ? SourcePose[SourceBoneIdxB] : FTransform::Identity;
		
		int32 TargetBoneIdxA = NodeRuntimeData[NodeIdxA].TargetSkelIndex;
		int32 TargetBoneIdxB = NodeRuntimeData[NodeIdxB].TargetSkelIndex;
		
		if (TargetBoneIdxA == INDEX_NONE || TargetBoneIdxB == INDEX_NONE)
		{
			continue;
		}
		
		// Allow amplify for non-fixed attach/target pairs
		bool bAmplifyPair = (!AttributeGraphData.Nodes[NodeIdxA].bIsFixed && !AttributeGraphData.Nodes[NodeIdxB].bIsFixed)
							&& (AttributeGraphData.Nodes[NodeIdxA].bAttachBone || AttributeGraphData.Nodes[NodeIdxB].bAttachBone);
		
		// TODO: Properly handle constraint types here
		ERelativeIKNodeConstraintType ConstraintType = AttributeGraphData.Edges[EdgeIdx].ConstraintType;
		FVector PlaneNormalB = FVector(AttributeGraphData.Edges[EdgeIdx].PlaneNormal);
		
		const TArray<FTransform>& TargetPose = OutPoseOverlay.GetBasePose();
		const FTransform TargetBoneTfmA = TargetPose.IsValidIndex(TargetBoneIdxA) ? OutPoseOverlay[TargetBoneIdxA] : FTransform::Identity;
		const FTransform TargetBoneTfmB = TargetPose.IsValidIndex(TargetBoneIdxB) ? OutPoseOverlay[TargetBoneIdxB] : FTransform::Identity;
		
		// Compute source transforms and source-space vertex distance
		FVector SourceVertA(AttributeFrameData.LocalPairPts[2*EdgeIdx+0]);
		FVector SourceVertB(AttributeFrameData.LocalPairPts[2*EdgeIdx+1]);
		

		FRelativeBodyTransform SourceTfmA;
		FRelativeBodyTransform SourceTfmB;
		ComputeSourceBodyTransform(SourceTfmA, NodeIdxA, SourceBoneTfmA, SourceScale);
		ComputeSourceBodyTransform(SourceTfmB, NodeIdxB, SourceBoneTfmB, SourceScale);

		FVector SourceVertCompPosA = ApplyBodyTransform(SourceTfmA, SourceVertA);
		FVector SourceVertCompPosB = ApplyBodyTransform(SourceTfmB, SourceVertB);
		if (bIsFloorConstraint)
		{
			SourceVertCompPosB = FVector(SourceVertCompPosA[0],SourceVertCompPosA[1], 0);
			SourceVertB = InverseBodyTransform(SourceTfmB, SourceVertCompPosB);
		}

		// Compute Source pair verts as represented in alternate pair body local space: (A in B: A_B) or (B in A: B_A)
		FVector SourceVertA_B = InverseBodyTransform(SourceTfmB, SourceVertCompPosA);
		FVector SourceVertB_A = InverseBodyTransform(SourceTfmA, SourceVertCompPosB);
	
		//---------------------------------
		// Get verts retargeted using physics body oriented scale

		FRelativeBodyTransform TargetTfmA;
		FRelativeBodyTransform TargetTfmB;
		ComputeTargetBodyTransform(TargetTfmA, NodeIdxA, TargetBoneTfmA);
		ComputeTargetBodyTransform(TargetTfmB, NodeIdxB, TargetBoneTfmB);

		// Compute A body vert represented in component space relative to A (_A) and B (_B) bodies
		FVector TargetVertPosA_A = ApplyBodyTransform(TargetTfmA, SourceVertA);
		FVector TargetVertPosA_B = ApplyBodyTransform(TargetTfmB, SourceVertA_B);

		// Compute B body vert represented in component space relative to A (_A) and B (_B) bodies
		FVector TargetVertPosB_B = ApplyBodyTransform(TargetTfmB, SourceVertB);
		FVector TargetVertPosB_A = ApplyBodyTransform(TargetTfmA, SourceVertB_A);
		
		if (bIsFloorConstraint)
        {
        	TargetVertPosA_B = TargetVertPosA_A;
        	TargetVertPosB_B = FVector(TargetVertPosA_A[0],TargetVertPosA_A[1], 0);
        	TargetVertPosB_A = TargetVertPosB_B;
        }
	
		// These are the target midpoint positions used for spring constraints in PhysicalIK
		const double RetargetSpringAlpha = Settings.RetargetSpringAlpha;
		FVector TargetSpringVert_A = FMath::Lerp(TargetVertPosA_A,TargetVertPosB_A, RetargetSpringAlpha);
		FVector TargetSpringVert_B = FMath::Lerp(TargetVertPosA_B, TargetVertPosB_B, RetargetSpringAlpha);
		
		FVector TargetBonePos_A = TargetBoneTfmA.GetLocation();
		FVector TargetBonePos_B = TargetBoneTfmB.GetLocation();
		
		// Rescale for distance checks if "Ignore sources scale" is on
		FVector SourceDistVec = SourceVertCompPosB - SourceVertCompPosA;
		FVector TargetDistVec = TargetVertPosB_B - TargetVertPosA_A;
		// NOTE: We leave SourceVertDist unscaled (+/- "vector") so we can use it for target offset later
		// TODO: More general solution is to compute local-space project (maybe complicated for InPlane case)
		double SourceVertDist = -1.0;
		if (ConstraintType == ERelativeIKNodeConstraintType::Full)
		{
			SourceVertDist = SourceDistVec.Length();
		}
		else
		{
			FVector SourceCompNormB = ApplyBodyTransformNormal(SourceTfmB, PlaneNormalB);
			double SourceNormDist = FVector::DotProduct(SourceDistVec, -SourceCompNormB);
			
			if (ConstraintType == ERelativeIKNodeConstraintType::Normal)
			{
				SourceVertDist = SourceNormDist;
			}
			// TODO: clean up and handle InPlane constraints (possibly soft InPlane/Normal combo)
			// else if (ConstraintType == ERelativeIKNodeConstraintType::InPlane)
			// {
			// 	FVector SourcePlaneOffsetVec = -SourceNormDist * SourceCompNormB;
			// 	FVector SourceInPlaneVec = SourceDistVec - SourcePlaneOffsetVec;
			// 	SourceVertDist = SourceInPlaneVec.Length();
			// }
		}
		
		// TODO: Descide if -dist (planar projections) should be left alone since technically they are a weight issue
		double ScaledSourceVertDist =  InvSourceScale * FMath::Abs(SourceVertDist);
		double LinearWeight = FMath::Clamp(1.0 - (ScaledSourceVertDist / Settings.DistanceThreshold), 0.0, 1.0);
		double SourceWeight = GetDistanceWeight(Settings.DistanceWeightMode, ScaledSourceVertDist, Settings.DistanceThreshold, Settings.DistHalfPointLambda);
		double Weight = SourceWeight;
		FVector WeightMultiplier = FVector::OneVector;
		// Offset vector (A -> B) solver tries to get this offset -> 0
		FVector TargetOffsetVec = FVector::ZeroVector;
		FVector TargetRadialA = FVector::ZeroVector;
		FVector TargetRadialB = FVector::ZeroVector;
		if (ConstraintType == ERelativeIKNodeConstraintType::Full)
		{
			TargetOffsetVec = TargetSpringVert_B - TargetSpringVert_A;
			TargetRadialA = TargetSpringVert_A - TargetBonePos_A;
			TargetRadialB = TargetSpringVert_B - TargetBonePos_B;
		}
		else if (ConstraintType == ERelativeIKNodeConstraintType::Normal)
		{
			FVector TargetCompNormB = ApplyBodyTransformNormal(TargetTfmB, PlaneNormalB);
			double TargetNormDist = FVector::DotProduct(TargetDistVec, -TargetCompNormB);
			double TargetOffsetDist = (SourceVertDist - TargetNormDist);
			TargetOffsetVec = TargetOffsetDist * TargetCompNormB;
			
			FVector FullRadialA = TargetVertPosA_A - TargetBonePos_A;
			FVector FullRadialB = TargetVertPosB_B - TargetBonePos_B;
			TargetRadialA = FullRadialA.ProjectOnToNormal(-TargetCompNormB);
			TargetRadialB = FullRadialB.ProjectOnToNormal(TargetCompNormB);
			
			// TODO: Need to actually form orthonormal basis (probably at bake-time) and properly compute weighting diagonal
			// For now can just use comp-sqr because we are only using global plane constraints (e.g. [0,0,1])
			WeightMultiplier = TargetCompNormB * TargetCompNormB;
			if (bIsFloorConstraint)
			{
				// Use FloorThreshold Instead
				SourceWeight = GetDistanceWeight(Settings.DistanceWeightMode, ScaledSourceVertDist, Settings.FloorThreshold, Settings.DistHalfPointLambda);
				// Offset vector (A -> Floor(B)) solver tries to get this offset -> 0
				double TargetFloorOffset = FMath::Max(-TargetNormDist, -Settings.DistHalfPointLambda*Settings.FloorThreshold);
				// TODO: See above note (should all planar projections be left +/-)?
				// Recompute source projection here (makes sure source weight is large for below-floor points)
				double TargetWeight = GetDistanceWeight(Settings.DistanceWeightMode, -TargetFloorOffset, Settings.DistHalfPointLambda*Settings.FloorThreshold, Settings.DistHalfPointLambda);
				TargetOffsetVec = FMath::Lerp(TargetFloorOffset, TargetOffsetDist, SourceWeight) * TargetCompNormB;
				Weight = Settings.FloorConstraintScalar * FMath::Lerp(TargetWeight, 1.0, SourceWeight);
			}
		}
	
		FDoubleInterval FeasibleRange_A(0.0, 1.0);
		FDoubleInterval FeasibleRange_B(0.0, 1.0);
	
		bool bNoFeasCheckA = AttributeGraphData.Nodes[NodeIdxA].bAttachBone || AttributeGraphData.Nodes[NodeIdxA].bIsFixed;
		bool bNoFeasCheckB = AttributeGraphData.Nodes[NodeIdxB].bAttachBone || AttributeGraphData.Nodes[NodeIdxB].bIsFixed;
	
		// TODO: Rethink feasibility (shape preservation/fixed verts/prop constraints)
		if (!bNoFeasCheckA)
		{
			ComputeNodeFeasibilityRange(FeasibleRange_A, OutPoseOverlay, NodeIdxA, TargetOffsetVec);
		}
		if (!bNoFeasCheckB)
		{
			ComputeNodeFeasibilityRange(FeasibleRange_B, OutPoseOverlay, NodeIdxB, -TargetOffsetVec);
		}
	
		// TODO: Compute realistic alphas for feasibility
		double ContactBlendWeight = LinearWeight;
		double FeasibilityWeight_A = FMath::Lerp(FeasibleRange_A.Min, FeasibleRange_A.Max, ContactBlendWeight);
		double FeasibilityWeight_B = FMath::Lerp(FeasibleRange_B.Min, FeasibleRange_B.Max, ContactBlendWeight);
	
		// We don't actually care what fixed vert target offsets get because they only contribute to offset matrix
		double FixedTargetWeight_A = (AttributeGraphData.Nodes[NodeIdxB].bIsFixed) ? FeasibilityWeight_A : 1.0;
		double FixedTargetWeight_B = (AttributeGraphData.Nodes[NodeIdxA].bIsFixed) ? FeasibilityWeight_B : 1.0;
	
		FVector WeightedOffset_A = FixedTargetWeight_A * TargetOffsetVec;
		FVector WeightedOffset_B = -FixedTargetWeight_B * TargetOffsetVec;
	
		// FVector WeightedTargetOffset_O = TargetOffsetVec * (Settings.bMultiBoneSolve? 0.5*(FeasibilityWeight_O+FeasibilityWeight_P): FeasibilityWeight_O);
		// FVector WeightedTargetOffset_P = -TargetOffsetVec * (Settings.bMultiBoneSolve? 0.5*(FeasibilityWeight_O+FeasibilityWeight_P): FeasibilityWeight_P);
	
		// TODO: Normalize by attach scale here (is there any downside?)
		FrameBoneConstraints[2*EdgeIdx+0].Radial = TargetRadialA / AttachScaleA;
		FrameBoneConstraints[2*EdgeIdx+1].Radial = TargetRadialB / AttachScaleB;
	
		FrameBoneConstraints[2*EdgeIdx+0].Offset = WeightedOffset_A;
		FrameBoneConstraints[2*EdgeIdx+1].Offset = WeightedOffset_B;
	
		// TODO: Use feasibility weight (ratio?) as alpha in multi-bone solve
		FrameBoneConstraints[2*EdgeIdx+0].FeasibilityWeight = FeasibilityWeight_A;
		FrameBoneConstraints[2*EdgeIdx+1].FeasibilityWeight = FeasibilityWeight_B;
	
		FrameBoneConstraints[2*EdgeIdx+0].Weight = Weight;
		FrameBoneConstraints[2*EdgeIdx+1].Weight = Weight;
		
		FrameBoneConstraints[2*EdgeIdx+0].WeightVec = WeightMultiplier;
		FrameBoneConstraints[2*EdgeIdx+1].WeightVec = WeightMultiplier;
	
		FrameBoneConstraints[2*EdgeIdx+0].SourceDist = ScaledSourceVertDist;
		FrameBoneConstraints[2*EdgeIdx+1].SourceDist = ScaledSourceVertDist;
		
		FrameBoneConstraints[2*EdgeIdx+0].bAmplifyCloseWeight = bAmplifyPair;
		FrameBoneConstraints[2*EdgeIdx+1].bAmplifyCloseWeight = bAmplifyPair;
		
#if WITH_EDITOR
		// Debug draw verts
		if (Settings.bDebugDraw)
		{
			FName TargetBoneA = ApplyBodyMap(AttributeGraphData.Nodes[NodeIdxA].BoneName);
			FName TargetBoneB = ApplyBodyMap(AttributeGraphData.Nodes[NodeIdxB].BoneName);
			
			bool bNormalConstraint = ConstraintType == ERelativeIKNodeConstraintType::Normal;
			bool bFullDebugA = TargetBoneA != NAME_None && Settings.DebugFullRetargetPairBones.Contains(TargetBoneA) && !bNormalConstraint;
			bool bFullDebugB = TargetBoneB != NAME_None && Settings.DebugFullRetargetPairBones.Contains(TargetBoneB) && !bNormalConstraint;
			
			FVector DbgSourceA_A = SourceVertCompPosA;
			FVector DbgSourceB_B = SourceVertCompPosB;
			FVector DbgTargetA_A = TargetBoneTfmA.InverseTransformPosition(TargetVertPosA_A);
			FVector DbgTargetB_B = TargetBoneTfmB.InverseTransformPosition(TargetVertPosB_B);
			
			DebugInfo.SourcePairVerts.Add({NodeIdxA, NodeIdxB, DbgSourceA_A, DbgSourceB_B, false, FVector::ZeroVector, FVector::ZeroVector, SourceWeight});
			if (bFullDebugA || bFullDebugB)
			{
				DebugInfo.TargetPairVerts.Add({NodeIdxA, NodeIdxB, DbgTargetA_A, DbgTargetB_B, true, TargetBoneTfmA.InverseTransformPosition(TargetVertPosB_A), TargetBoneTfmB.InverseTransformPosition(TargetVertPosA_B), Weight});
			}
			else
			{
				DebugInfo.TargetPairVerts.Add({NodeIdxA, NodeIdxB, DbgTargetA_A, DbgTargetB_B, false, FVector::ZeroVector, FVector::ZeroVector, Weight});
			}
			
			TArray<FDebugRelativeTargetPairSpace>& DebugPairSpaces = DebugInfo.PairRetargetInfo;
			DebugPairSpaces[2*EdgeIdx+0] = FDebugRelativeTargetPairSpace{TargetVertPosA_A, TargetVertPosA_A-TargetOffsetVec, FeasibilityWeight_A, FeasibleRange_A};
			DebugPairSpaces[2*EdgeIdx+1] = FDebugRelativeTargetPairSpace{TargetVertPosB_B, TargetVertPosB_B+TargetOffsetVec, FeasibilityWeight_B, FeasibleRange_B};
		}
#endif //WITH_EDITOR
		
	}
}

void FIKRetargetRelativeIKOp::AmplifyImportanceWeights()
{
	TArray<int32> AmplifyTargetIdx;
	double MaxEffectWeight = 0.0;
	int32 NumTargets = RelativeIKTargetContainer.NumTargets();
	AmplifyTargetIdx.Reset(NumTargets);
	for (int32 TargetIdx = 0; TargetIdx < NumTargets; ++TargetIdx)
	{
		TArrayView<const int32> EffectIndices = RelativeIKTargetContainer.GetEffectIndices(TargetIdx);
		if (EffectIndices.IsEmpty())
		{
			continue;
		}
				
		bool bAmplifyBone = false;
		double TotalWeight = 0.0;
		for (int Index : EffectIndices)
		{
			const FRelativeIKFrameBoneConstraint& BoneConstraint = FrameBoneConstraints[Index];
			if (FMath::IsNearlyZero(BoneConstraint.Weight))
			{
				continue;
			}
			
			if (BoneConstraint.bAmplifyCloseWeight && BoneConstraint.SourceDist <= Settings.AmplifyCloseThreshold)
			{
				bAmplifyBone = true;
				continue;
			}
			
			double TargetWeight = BoneConstraint.Weight;
			TotalWeight += TargetWeight;
		}
		
		if (bAmplifyBone)
		{
			AmplifyTargetIdx.Add(TargetIdx);
		}
		
		// TODO: Is applying max across all amplify weights reasonable?
		MaxEffectWeight = FMath::Max(MaxEffectWeight, TotalWeight);
	}
	
	const double AmpWeight = MaxEffectWeight * Settings.AmplifyScale;
	for (int32 TargetIdx : AmplifyTargetIdx)
	{
		TArrayView<const int32> EffectIndices = RelativeIKTargetContainer.GetEffectIndices(TargetIdx);
		for (int Index : EffectIndices)
		{
			FRelativeIKFrameBoneConstraint& BoneConstraint = FrameBoneConstraints[Index];
			if (!BoneConstraint.bAmplifyCloseWeight || BoneConstraint.SourceDist > Settings.AmplifyCloseThreshold)
			{
				continue;
			}
			
			const double Weight = BoneConstraint.Weight;
			if (Weight >= AmpWeight)
			{
				continue;
			}
			
			double BlendAlpha = FMath::Clamp((Settings.AmplifyCloseThreshold - BoneConstraint.SourceDist) / (Settings.AmplifyCloseThreshold - Settings.AmplifyCloseDistance), 0.0, 1.0);
			double BlendWeight = FMath::Lerp(BoneConstraint.Weight, AmpWeight, BlendAlpha);
			
			BoneConstraint.Weight = BlendWeight;
		}
	}
}

void FIKRetargetRelativeIKOp::InitializePinData(const FIKRetargetProcessor& Processor)
{
	// get skeletons we are copying from/to
	const FRetargetSkeleton& SourceSkeleton = Processor.GetSkeleton(ERetargetSourceOrTarget::Source);
	const FRetargetSkeleton& TargetSkeleton = Processor.GetSkeleton(ERetargetSourceOrTarget::Target);

	// get retarget pose of source and target
	const TArray<FTransform>& SourceRetargetRefPose = SourceSkeleton.RetargetPoses.GetGlobalRetargetPose();
	const TArray<FTransform>& TargetRetargeRefPose = TargetSkeleton.RetargetPoses.GetGlobalRetargetPose();
	
	PinBoneData.Reset(Settings.PinPropBones.Num());
	for (int32 SettingId = 0; SettingId < Settings.PinPropBones.Num(); ++SettingId)
	{
		const FPinBoneSettings& PinBoneInfo = Settings.PinPropBones[SettingId];
		FName SourceBoneName = PinBoneInfo.SourceBoneName;
		FName TargetBoneName = ApplyBodyMap(SourceBoneName);
		if (SourceBoneName == NAME_None || TargetBoneName == NAME_None)
		{
			continue;
		}
		
		int32 PropBoneIdx = SourceSkeleton.FindBoneIndexByName(SourceBoneName);
		if (PropBoneIdx == INDEX_NONE)
		{
			continue;
		}
		
		int32 TargetBoneIdx = TargetSkeleton.FindBoneIndexByName(TargetBoneName);
		if (TargetBoneIdx == INDEX_NONE)
		{
			continue;
		}
		
		// get relevant transforms from the retarget poses
		FTransform PropBoneParentRefPoseGlobal = GetParentTransform(SourceSkeleton, PropBoneIdx, SourceRetargetRefPose);
		FTransform PropBoneRefPoseGlobal = SourceRetargetRefPose[PropBoneIdx];
		
		FTransform TargetBoneParentRefPoseGlobal = GetParentTransform(TargetSkeleton, TargetBoneIdx, TargetRetargeRefPose);
		FTransform TargetBoneRefPoseGlobal = TargetRetargeRefPose[TargetBoneIdx];
		
		FRelativeIKPinBoneData PinData;
		PinData.TranslationMode = PinBoneInfo.TranslationMode;
		PinData.RotationMode = PinBoneInfo.RotationMode;
		PinData.ScaleMode = PinBoneInfo.ScaleMode;
		
		PinData.TargetBone = TargetBoneName;
		
		PinData.SourceBoneIndex = PropBoneIdx;
		PinData.TargetBoneIndex = TargetBoneIdx;

		PinData.AttachScale = PinBoneInfo.AttachScale;
		PinData.SourceTargetOffsetTfm = PropBoneRefPoseGlobal.GetRelativeTransform(TargetBoneRefPoseGlobal);
		PinData.SourceLocalRefTfm = PropBoneParentRefPoseGlobal.GetRelativeTransform(PropBoneRefPoseGlobal);
		PinData.TargetLocalRefTfm = TargetBoneParentRefPoseGlobal.GetRelativeTransform(TargetBoneRefPoseGlobal);
		PinData.RefRotDelta = TargetBoneRefPoseGlobal.GetRotation() * PropBoneRefPoseGlobal.GetRotation().Inverse();
		
		PinData.PropPhysicsAsset = PinBoneInfo.PropPhysicsAsset;
		
		PinBoneData.Add(PinData);
	}
}

void FIKRetargetRelativeIKOp::PreupdateTargetPins(
	const FIKRetargetProcessor& Processor,
	const TArray<FTransform>& InSourceGlobalPose,
	FPoseOverlay& OutPoseOverlay)
{
	for (FRelativeIKPinBoneData& PinData : PinBoneData)
	{
		FName TargetPropBone = PinData.TargetBone;
		// Will calculate non-target pins in ApplyAfterParent
		int32 PropTargetIdx = RelativeIKTargetContainer.FindTargetByBone(TargetPropBone);
		if (PropTargetIdx == INDEX_NONE)
		{
			continue;
		}
		
		int32 TargetNodeIdx = RelativeIKTargetContainer.GetNodeIndex(PropTargetIdx);
		int32 TargetBoneIdx = PinData.TargetBoneIndex;
		FTransform PinTransform = ComputePinBoneTransform(PinData, Processor, InSourceGlobalPose, OutPoseOverlay.GetBasePose());
		// TODO: Should we separately handle scale later (or put this in general computation)?
		if (Settings.bDryRun)
		{
			PinTransform.SetScale3D(FVector(PinData.AttachScale));
		}
		else
		{
			PinTransform.AddToTranslation(NodeDeltaData[TargetNodeIdx].PrevPropDeltaPos);
			PinTransform.SetScale3D(FVector(NodeDeltaData[TargetNodeIdx].PrevAttachScale));
		}
		OutPoseOverlay.OverlayTransform(TargetBoneIdx) = PinTransform;
	}
}

void FIKRetargetRelativeIKOp::PreupdateTargetOverlayTransforms(FPoseOverlay& OutPoseOverlay)
{
	for (int32 TargetIdx = 0; TargetIdx < RelativeIKTargetContainer.NumTargets(); ++TargetIdx)
	{
		FIKRigGoal* TargetIKGoal = RelativeIKTargetContainer.Targets[TargetIdx].IKGoal;
		if (TargetIKGoal == nullptr)
		{
			continue;
		}
		
		int32 TargetNodeIdx = RelativeIKTargetContainer.GetNodeIndex(TargetIdx);
		int32 TargetSkelIdx = NodeRuntimeData[TargetNodeIdx].TargetSkelIndex;
		
		const FTransform& FKPose = OutPoseOverlay.GetBasePose()[TargetSkelIdx]; 
		FVector GoalLoc = GoalLocBlendCompSpace(TargetIKGoal, FKPose);
		FTransform OutTfm = OutPoseOverlay.OverlayTransform(TargetSkelIdx);
		OutTfm.SetLocation(GoalLoc);
	}
}

FTransform FIKRetargetRelativeIKOp::ComputePinBoneTransform(
		const FRelativeIKPinBoneData& PinData,
		const FIKRetargetProcessor& Processor,
		const TArray<FTransform>& InSourceGlobalPose,
		const TArray<FTransform>& OutTargetGlobalPose)
{
	int32 SourceBoneIdx = PinData.SourceBoneIndex;
	int32 TargetBoneIdx = PinData.TargetBoneIndex;
	
	const FRetargetSkeleton& SourceSkeleton = Processor.GetSkeleton(ERetargetSourceOrTarget::Source);
	const FRetargetSkeleton& TargetSkeleton = Processor.GetSkeleton(ERetargetSourceOrTarget::Target);
	
	const FTransform& SourceTransform = InSourceGlobalPose[SourceBoneIdx]; 
	FTransform TargetTransform = SourceTransform;
	
	// get the current translational offset of BoneToCopyFrom relative to it's parent
	auto GetSourceLocalBoneVector = [SourceSkeleton, SourceBoneIdx, InSourceGlobalPose]()
	{
		const FTransform& SourceTransform = InSourceGlobalPose[SourceBoneIdx];
		const FTransform& ParentTransform = GetParentTransform(SourceSkeleton, SourceBoneIdx, InSourceGlobalPose);
		return SourceTransform.GetTranslation() - ParentTransform.GetTranslation();
	};
	
	// generate translational offset
	switch (PinData.TranslationMode)
	{
	case EPinBoneTranslationMode::CopyGlobalPosition:
		{
			TargetTransform.SetTranslation(SourceTransform.GetTranslation());
			break;
		}
		
	case EPinBoneTranslationMode::CopyGlobalPositionAndMaintainOffset:
		{
			TargetTransform.SetTranslation((PinData.SourceTargetOffsetTfm * SourceTransform).GetTranslation());
			break;
		}
		
	case EPinBoneTranslationMode::CopyLocalPosition:
		{
			const FVector SourceLocalVector = GetSourceLocalBoneVector();
			const FTransform& TargetParentTfm = GetParentTransform(TargetSkeleton, TargetBoneIdx, OutTargetGlobalPose);
			TargetTransform.SetTranslation(TargetParentTfm.GetTranslation() + SourceLocalVector);
			break;
		}
		
	case EPinBoneTranslationMode::CopyLocalPositionRelativeOffset:
		{
			const FVector SourceLocalVector = GetSourceLocalBoneVector();
			double SourceBoneLength;
			FVector SourceTranslationDir;
			SourceLocalVector.ToDirectionAndLength(SourceTranslationDir, SourceBoneLength);
			
			const double RestPoseLengthDifference = PinData.TargetLocalRefTfm.GetTranslation().Size() - PinData.SourceLocalRefTfm.GetTranslation().Size();
			const FVector SourceRelativeOffset = SourceTranslationDir * (SourceBoneLength + RestPoseLengthDifference);
		
			const FTransform& ParentOfBoneToCopyToCurrent = GetParentTransform(TargetSkeleton, TargetBoneIdx, OutTargetGlobalPose);
			TargetTransform.SetTranslation(ParentOfBoneToCopyToCurrent.GetTranslation() + SourceRelativeOffset);
			break;
		}
		
	case EPinBoneTranslationMode::CopyLocalPositionRelativeScaled:
		{
			const FVector SourceLocalVector = GetSourceLocalBoneVector();
			double SourceBoneLength;
			FVector SourceTranslationDir;
			SourceLocalVector.ToDirectionAndLength(SourceTranslationDir, SourceBoneLength);
			
			const double SourceRefBoneLength = PinData.SourceLocalRefTfm.GetTranslation().Size();
			const double TargetRefBoneLength = PinData.TargetLocalRefTfm.GetTranslation().Size();
			const double BoneLengthScaleFactor = (!FMath::IsNearlyZero(SourceRefBoneLength)) ? TargetRefBoneLength / SourceRefBoneLength : 0.0;
			
			const FVector BoneToCopyFromRelativeOffset = SourceTranslationDir * (SourceBoneLength * BoneLengthScaleFactor);
		
			const FTransform& ParentOfBoneToCopyToCurrent = GetParentTransform(TargetSkeleton, TargetBoneIdx, OutTargetGlobalPose);
			TargetTransform.SetTranslation(ParentOfBoneToCopyToCurrent.GetTranslation() + BoneToCopyFromRelativeOffset);
			break;
		}
		
	default:
		ensureAlwaysMsgf(false, TEXT("Missing translation offset mode."));
		break;
	}

	// generate rotational offset
	switch (PinData.RotationMode)
	{
	case EPinBoneRotationMode::CopyGlobalRotation:
		{
			TargetTransform.SetRotation(SourceTransform.GetRotation());
			break;
		}
	case EPinBoneRotationMode::MaintainOffsetFromBoneToCopyFrom:
		{
			// apply "copy from" rotation plus delta
			TargetTransform.SetRotation(PinData.RefRotDelta * SourceTransform.GetRotation());
			break;
		}
		
	default:
		ensureAlwaysMsgf(false, TEXT("Missing rotation offset mode."));
		break;
	}
	
	// scale offset (non-dynamic)
	switch (PinData.ScaleMode)
	{
	case EPinBoneScaleMode::CopySourceScale:
		{
			TargetTransform.SetScale3D(SourceTransform.GetScale3D());
			break;
		}
	case EPinBoneScaleMode::ApplyFixedScale:
		{
			TargetTransform.SetScale3D(FVector(PinData.AttachScale));
			break;
		}
	default:
		ensureAlwaysMsgf(false, TEXT("Missing scale mode."));
		break;
	}
	
	return TargetTransform;
}

const FTransform& FIKRetargetRelativeIKOp::GetParentTransform(const FRetargetSkeleton& Skeleton, const int32 BoneIndex, const TArray<FTransform>& InPose)
{
	int32 ParentIdx = Skeleton.GetParentIndex(BoneIndex);
	if (ParentIdx == INDEX_NONE)
	{
		return FTransform::Identity;
	}
	
	return InPose[ParentIdx];
}

void FIKRetargetRelativeIKOp::SetupNodeRuntimeData(FIKRetargetProcessor& Processor, const TArray<FTransform>& SourcePose, const FPoseOverlay& PoseOverlay)
{
	const FRetargetSkeleton& SourceSkel = Processor.GetSkeleton(ERetargetSourceOrTarget::Source);
	const FRetargetSkeleton& TargetSkel = Processor.GetSkeleton(ERetargetSourceOrTarget::Target);
	
	// Use last-index + 1 for "Global" bone (currently used for Floor constraints)
	GlobalIndicatorIndex = FMath::Max(SourceSkel.BoneNames.Num(), TargetSkel.BoneNames.Num());
	
	const int32 NumNodes = AttributeGraphData.Nodes.Num();
	NodeRuntimeData.Init({}, NumNodes);
	
	// TODO: Generalize this as base-setup or specialization for relative ops (pelvis as well)
	// Setup node runtime data
	for (int32 NodeIdx=0; NodeIdx < AttributeGraphData.Nodes.Num(); ++NodeIdx)
	{
		// TODO: Check if we need this (init vs. uninit):
		NodeRuntimeData[NodeIdx].SourceSkelIndex = INDEX_NONE;
		NodeRuntimeData[NodeIdx].TargetSkelIndex = INDEX_NONE;
		NodeRuntimeData[NodeIdx].TargetOffsetTfm = FTransform::Identity;
		NodeRuntimeData[NodeIdx].TargetDeltaRot = FQuat::Identity;
		NodeRuntimeData[NodeIdx].ChainStartBoneIndex = INDEX_NONE;
		NodeRuntimeData[NodeIdx].ChainLength = 0.0;
		NodeRuntimeData[NodeIdx].FixedAttachScale = 1.0;
		
		// TODO: More general special (global) bone handling
		FName TargetBoneName = NAME_None;
		bool bGlobalBone = AttributeGraphData.Nodes[NodeIdx].BoneName == FName("Floor"); 
		if (!bGlobalBone)
		{
			// Standard bone/mapping handling (get indices in source/target skel)
			FName SourceBoneName = AttributeGraphData.Nodes[NodeIdx].BoneName;
			int32 SourceBoneIdx = SourceSkel.FindBoneIndexByName(SourceBoneName);
			if (SourceBoneIdx == INDEX_NONE)
			{
				continue;
			}
			
			// TODO: Use IK chains and/or (add) FSimpleBoneMap for mapping
			TargetBoneName = ApplyBodyMap(SourceBoneName);
			int32 TargetBoneIdx = TargetSkel.FindBoneIndexByName(TargetBoneName);
			if (TargetBoneIdx == INDEX_NONE)
			{
				continue;
			}
			
			NodeRuntimeData[NodeIdx].SourceSkelIndex = SourceBoneIdx;
			NodeRuntimeData[NodeIdx].TargetSkelIndex = TargetBoneIdx;
			
			// TODO: This is a lot of code, potentially make some helpers for some of these
			// Set up bone delta if valid poses
			if (SourceInitPose != nullptr)
			{
				const FQuat SourceRot = SourceInitPose->GlobalPose[SourceBoneIdx].GetRotation();
				const FQuat TargetInvRot = TargetInitPose->GlobalPose[TargetBoneIdx].GetRotation().Inverse();
				if (SourceRot.ContainsNaN() || TargetInvRot.ContainsNaN())
				{
					continue;
				}
				NodeRuntimeData[NodeIdx].TargetDeltaRot = TargetInvRot * SourceRot;
			}
			
			// Setup rot/trans/scale for target body (if available)
			const FKShapeElem* ShapeElem = FRelativeBodyPhysHelpers::FindBodyShape(TargetPhysicsAsset, TargetBoneName);
			if (ShapeElem != nullptr)
			{
				const FVector S = FRelativeBodyPhysHelpers::GetBodyOrientedScale(TargetPhysicsAsset, TargetBoneName);
				const FVector T = FRelativeBodyPhysHelpers::GetBodyTranslation(TargetPhysicsAsset, TargetBoneName);
				const FQuat R = FRelativeBodyPhysHelpers::GetBodyRotation(TargetPhysicsAsset, TargetBoneName);
				NodeRuntimeData[NodeIdx].TargetOffsetTfm = FTransform(R, T, S);
			}
		}
		else
		{
			// Special "global" bone, always > Source/Target skel bones length
			NodeRuntimeData[NodeIdx].SourceSkelIndex = GlobalIndicatorIndex;
			NodeRuntimeData[NodeIdx].TargetSkelIndex = GlobalIndicatorIndex;
		}
		
		// Use source transforms for props (not retargeted for now)
		if (AttributeGraphData.Nodes[NodeIdx].bAttachBone)
		{
			NodeRuntimeData[NodeIdx].TargetOffsetTfm = AttributeGraphData.Nodes[NodeIdx].LocalOffsetTfm;
		}
		
		// Set up resolved bone chain info for bone if it exists
		// TODO: Potentially only set this up for actual IKGoal targets
		UpdateNodeChainInfo(PoseOverlay, NodeIdx, TargetBoneName);
	}
}

void FIKRetargetRelativeIKOp::SetupRelativeIKTargets(FIKRetargetProcessor& Processor)
{
	FIKRigGoalContainer& GoalContainer = Processor.GetIKRigGoalContainer();
	TArray<FIKRigGoal>& IKGoals = GoalContainer.GetGoalArray();
	
	const FRetargetSkeleton& TargetSkel = Processor.GetSkeleton(ERetargetSourceOrTarget::Target);
	
	// TODO: Generalize this as base-setup or specialization for relative ops (pelvis as well)
	// Setup node targets (Either an IK goal or a pin bone)
	// NOTE: This specifically adds targets sorted by node idx which makes it (theoretically possible to binsearch on target node idx)
	for (int32 NodeIdx=0; NodeIdx < AttributeGraphData.Nodes.Num(); ++NodeIdx)
	{
		int32 TargetBoneIdx = NodeRuntimeData[NodeIdx].TargetSkelIndex;
		FName TargetBoneName = (TargetSkel.BoneNames.IsValidIndex(TargetBoneIdx)) ? TargetSkel.BoneNames[TargetBoneIdx] : NAME_None;
		if (TargetBoneName == NAME_None || AttributeGraphData.Nodes[NodeIdx].bIsFixed)
		{
			continue;
		}
		
		// Check if we should make this an ik goal target
		FIKRigGoal* IKGoal = IKGoals.FindByPredicate([TargetBoneName](const FIKRigGoal& Other){return Other.BoneName == TargetBoneName;});
		if (IKGoal)
		{
			RelativeIKTargetContainer.AddTarget(NodeIdx, TargetBoneName, IKGoal);
			continue;
		}
		
		FRelativeIKPinBoneData* PinBone = PinBoneData.FindByPredicate([TargetBoneName](const FRelativeIKPinBoneData& Other){return Other.TargetBone == TargetBoneName;});
		if (PinBone)
		{
			RelativeIKTargetContainer.AddTarget(NodeIdx, TargetBoneName, nullptr);
			// Pin bone may have non-unit scale factor
			NodeRuntimeData[NodeIdx].FixedAttachScale = PinBone->AttachScale;
		}
	}
	
	// Link targets to actual edges
	for (int32 EdgeNodeIdx=0; EdgeNodeIdx < AttributeGraphData.EdgeNodes.Num(); ++EdgeNodeIdx)
	{
		int32 NodeIdx = AttributeGraphData.EdgeNodes[EdgeNodeIdx].NodeIndex;
		int32 TargetIdx = RelativeIKTargetContainer.FindTargetIndex(NodeIdx);
		if (TargetIdx == INDEX_NONE)
		{
			continue;
		}
		
		// Effect node for target is it's OWN index (not other index in pair)
		RelativeIKTargetContainer.AddTargetEffectEdgeNode(TargetIdx, EdgeNodeIdx);
	}
}

void FIKRetargetRelativeIKOp::SetupNodeDeltaData(const TArray<FTransform>& SourcePose)
{
	// NOTE: This must run AFTER Target setup since that's where we set up PinBone -> FixedAttachScale
	
	// Initialize/reset delta data if sizes/hash don't match (otherwise we leave it alone to keep delta data stable)
	// TODO: Technically only need these for targets right now
	bool bChangedGraphData = GraphUID != AttributeGraphData.UID;
	bool bIncompatSize = NodeRuntimeData.Num() != NodeDeltaData.Num();
	if (bIncompatSize || bChangedGraphData)
	{
		GraphUID = AttributeGraphData.UID;
		NodeDeltaData.SetNumUninitialized(NodeRuntimeData.Num());
		for (int32 NodeIdx=0; NodeIdx < NodeRuntimeData.Num(); ++NodeIdx)
		{
			int32 SourceIdx = NodeRuntimeData[NodeIdx].SourceSkelIndex;
			const FTransform SourceTfm = (SourcePose.IsValidIndex(SourceIdx)) ? SourcePose[SourceIdx] : FTransform::Identity;
			NodeDeltaData[NodeIdx].PrevSourceLocation = SourceTfm.GetLocation();
			NodeDeltaData[NodeIdx].PrevAttachScale = NodeRuntimeData[NodeIdx].FixedAttachScale;
			NodeDeltaData[NodeIdx].PrevPropDeltaPos = FVector::ZeroVector;
		}
		
		bPropDampingInitialized = false;
	}
	
	// Force-reset PrevAttachScale (always fixed scale) if not prop scale solving
	// FIXME: Possibly set this up to just ignore scaling elsewhere instead?
	if (!Settings.bSolveWithPropScale)
	{
		for (int32 NodeIdx=0; NodeIdx < NodeRuntimeData.Num(); ++NodeIdx)
		{
			NodeDeltaData[NodeIdx].PrevAttachScale = NodeRuntimeData[NodeIdx].FixedAttachScale;
		}
	}
}

void FIKRetargetRelativeIKOp::UpdateNodeChainInfo(const FPoseOverlay& OutPoseOverlay, int32 NodeIdx, FName TargetBoneName)
{
	if (!CacheBoneChains.Contains(TargetBoneName))
	{
		return;
	}
	
	const FResolvedBoneChain* BoneChain = CacheBoneChains[TargetBoneName];

	// Compute chain length using transform list
	double ChainLength = 0.0;
	for (int32 ChainIdx = 1; ChainIdx < BoneChain->BoneIndices.Num(); ++ChainIdx)
	{
		const FVector PosA = OutPoseOverlay[BoneChain->BoneIndices[ChainIdx-1]].GetLocation();
		const FVector PosB = OutPoseOverlay[BoneChain->BoneIndices[ChainIdx]].GetLocation();
		ChainLength += FVector::Distance(PosB, PosA);
	}
	
	NodeRuntimeData[NodeIdx].ChainStartBoneIndex = BoneChain->BoneIndices[0];
	// TODO: Compare w/ InitialChainLength
	NodeRuntimeData[NodeIdx].ChainLength = ChainLength;
}


void FIKRetargetRelativeIKOp::SolveCoupledPairConstraints(TArray<FRelativeIKSolveResult>& SolveDeltas, const TArray<FVector>& InVelocity, const double DeltaTime)
{
	int32 NumTargets = RelativeIKTargetContainer.NumTargets();
	
	// Setup size of SolveDeltas
	SolveDeltas.SetNumUninitialized(NumTargets);
	for (int32 TargetIdx = 0; TargetIdx < NumTargets; ++TargetIdx)
	{
		SolveDeltas[TargetIdx].PositionDelta = FVector::ZeroVector;
		SolveDeltas[TargetIdx].BlendWeight = FVector::ZeroVector;
		SolveDeltas[TargetIdx].ScaleDelta = 0.0;
	}
	
	// Get targets/nodes that solve for scale as well
	TArray<int32> ScaleTargets;
	if (Settings.bSolveWithPropScale)
	{
		for (int32 TargetIdx = 0; TargetIdx < RelativeIKTargetContainer.NumTargets(); ++TargetIdx)
		{
			const int32 NodeIdx = RelativeIKTargetContainer.GetNodeIndex(TargetIdx);
			if (AttributeGraphData.Nodes[NodeIdx].bAllowScale)
			{
				ScaleTargets.Add(TargetIdx);
			}
		}
	}
	
	int32 NumScales = ScaleTargets.Num();
	
	// Setup matrix sizes
	Eigen::MatrixXd Weights = Eigen::MatrixXd::Zero(3*NumTargets+NumScales, 3*NumTargets+NumScales);
	Eigen::MatrixXd Offsets = Eigen::MatrixXd::Zero(3*NumTargets+NumScales, 1);
	
	BuildBlockDiagonalDeltas(Weights, Offsets, ScaleTargets);
	if (NumScales > 0)
	{
		BuildCoupledScaling(Weights, Offsets, ScaleTargets);
	}
	
	// Store diagonal weights (totals) since damping clears info
	TArray<double> KeepWeights;
	KeepWeights.SetNumZeroed(3*NumTargets);
	for (int32 Index = 0; Index < KeepWeights.Num(); ++Index)
	{
		KeepWeights[Index] = Weights(Index, Index);
	}
	
	// Solve full (possibly coupled matrix
	Eigen::MatrixXd Deltas(3*NumTargets+NumScales, 1);
	Eigen::LLT<Eigen::MatrixXd> MatrixSolver = Weights.selfadjointView<Eigen::Lower>().llt();
	Deltas = MatrixSolver.solve(Offsets);
	bool bNeedSolveAgain = false;
	
	if (NumScales > 0)
	{
		const int32 ScaleOffsetIdx = 3*NumTargets;
		for (int32 ScaleIdx = 0; ScaleIdx < NumScales; ++ScaleIdx)
		{
			const int32 ScaleRowIdx = ScaleOffsetIdx + ScaleIdx;
			const int32 ScaleTargetIdx = ScaleTargets[ScaleIdx];
			const int32 TargetNodeIdx = RelativeIKTargetContainer.GetNodeIndex(ScaleTargetIdx);
			
			const double FixedAttachScale = NodeRuntimeData[TargetNodeIdx].FixedAttachScale;
			const double AttachScale = NodeDeltaData[TargetNodeIdx].PrevAttachScale;
			
			if (Settings.bDebugDraw && Settings.bDryRun)
			{
				continue;
			}
			
			const double ScaleDeltaMax = Settings.PropScalarLearningRate*AttachScale;
			const double ScaleDelta = FMath::Clamp(Deltas(ScaleRowIdx), -ScaleDeltaMax,ScaleDeltaMax);
			const double ScaleLimit = Settings.PropScalarRange * FixedAttachScale;
			const double NewScale = FMath::Clamp(FixedAttachScale + ScaleDelta, FixedAttachScale-ScaleLimit, FixedAttachScale+ScaleLimit);
			const double ApplyScaleDelta = NewScale - FixedAttachScale;
			
			// Save Applied delta for the target
			SolveDeltas[ScaleTargetIdx].ScaleDelta = ApplyScaleDelta;
			// Update the position offsets with "fixed" scale deltas
			Offsets -= Weights.row(ScaleRowIdx).transpose() * ApplyScaleDelta;
			Weights.col(ScaleRowIdx).setZero();
			Weights.row(ScaleRowIdx).setZero();
			Weights(ScaleRowIdx,ScaleRowIdx) = 1.0;
			
			bNeedSolveAgain = true;
		}
	}
	
	if (Settings.bSolveWithPropDamping && bPropDampingInitialized)
	{
		// Damp position update for 
		for (int32 TargetIdx = 0; TargetIdx < RelativeIKTargetContainer.NumTargets(); ++TargetIdx)
		{
			const int32 NodeIdx = RelativeIKTargetContainer.GetNodeIndex(TargetIdx);
			if (!AttributeGraphData.Nodes[NodeIdx].bAttachBone)
			{
				continue;
			}
			
			// Clamp prop motion
			const FVector& PropVel = InVelocity[NodeIdx];
			for (int32 Dim = 0; Dim < 3; ++Dim)
			{
				const int32 AttachIdx = Dim*NumTargets + TargetIdx;
				// Attempt to make old range constant work with frame-rate agnostic velocity
				// const double VRef = 30.0f;
				// TODO: Think about better fps-agnostic params
				const double DampedDeltaMax = Settings.PropDampingLearningRate * (1 + FMath::Abs(PropVel[Dim]));
				const double DampedDelta = FMath::Clamp(Deltas(AttachIdx), -DampedDeltaMax,DampedDeltaMax);
				const double DampingLimit = Settings.PropDampingRange * (1 + NodeDeltaData[NodeIdx].PrevPropDeltaPos.Length());
				const double NewDampedDelta = FMath::Clamp(DampedDelta, -DampingLimit, DampingLimit);
				
				Offsets -= Weights.row(AttachIdx).transpose() * NewDampedDelta;
				Weights.col(AttachIdx).setZero();
				Weights.row(AttachIdx).setZero();
				
				Offsets(AttachIdx) = NewDampedDelta;
				Weights(AttachIdx,AttachIdx) = 1.0;
				bNeedSolveAgain = true;
					
				NodeDeltaData[NodeIdx].PrevPropDeltaPos[Dim] += NewDampedDelta;
			}
		}
	}
	else
	{
		for (int32 TargetIdx = 0; TargetIdx < RelativeIKTargetContainer.NumTargets(); ++TargetIdx)
		{
			const int32 NodeIdx = RelativeIKTargetContainer.GetNodeIndex(TargetIdx);
			if (!AttributeGraphData.Nodes[NodeIdx].bAttachBone)
			{
				continue;
			}
			for (int32 Dim = 0; Dim < 3; ++Dim)
			{
				const int32 AttachIdx = Dim*NumTargets + TargetIdx;
				NodeDeltaData[NodeIdx].PrevPropDeltaPos[Dim] += Deltas(AttachIdx);
			}
		}
		bPropDampingInitialized = true;
	}
	
	if (bNeedSolveAgain)
	{
		// Solve again for fixed scales
		Eigen::LLT<Eigen::MatrixXd> SubmatrixSolver = Weights.topLeftCorner(3*NumTargets, 3*NumTargets).selfadjointView<Eigen::Lower>().llt();
		Deltas.topRows(3*NumTargets) = SubmatrixSolver.solve(Offsets.topRows(3*NumTargets));
	}
	
	for (int32 TargetIdx = 0; TargetIdx < NumTargets; ++TargetIdx)
	{
		FVector TotalWeight = FVector::ZeroVector;
		for (int32 Dim = 0; Dim < 3; ++Dim)
		{
			const int32 DimOffsetIdx = NumTargets * Dim;
			TotalWeight[Dim] = KeepWeights[DimOffsetIdx+TargetIdx];
		}
		
		if (FMath::IsNearlyZero(TotalWeight.GetMax()))
		{
			continue;
		}
		
		// Do nonlinear saturation early so we have finalish blendweight for further calcs
		SolveDeltas[TargetIdx].BlendWeight = FVector::Min(FVector::OneVector, TotalWeight*FMath::Clamp(Settings.ContributionSumWeight, 0.0f, 1.0f));
		
		// Get delta vec with zeros on low-weight rows
		SolveDeltas[TargetIdx].PositionDelta = FVector{
			(!FMath::IsNearlyZero(TotalWeight.X)) ? Deltas(0*NumTargets+TargetIdx) : 0.0,
			(!FMath::IsNearlyZero(TotalWeight.Y)) ? Deltas(1*NumTargets+TargetIdx) : 0.0,
			(!FMath::IsNearlyZero(TotalWeight.Z)) ? Deltas(2*NumTargets+TargetIdx) : 0.0,
		};
	}
}

void FIKRetargetRelativeIKOp::BuildBlockDiagonalDeltas(Eigen::MatrixXd& Weights, Eigen::MatrixXd& Offsets, const TArray<int32>& ScaleTargets)
{
	// Setup block in block-diagonal weight matrix (also accumulate relevant offset rows)
	int32 NumTargets = RelativeIKTargetContainer.NumTargets();
	// Add Regularization for standard terms
	for (int32 TargetIdx = 0; TargetIdx < NumTargets; ++TargetIdx)
	{
		// If prop damping prop targets use prop regularization
		int32 NodeIdx = RelativeIKTargetContainer.GetNodeIndex(TargetIdx);
		bool bAttachBone = AttributeGraphData.Nodes[NodeIdx].bAttachBone;
		const double TargetRegularization = bAttachBone ? Settings.PropBoneRegularization : Settings.MultiBoneRegularization;
		for (int32 Dim=0; Dim < 3; ++Dim)
		{
			int32 OffsetIdx = NumTargets * Dim;
			Weights(TargetIdx+OffsetIdx, TargetIdx+OffsetIdx) = TargetRegularization;
		}
	}
	
	for (int32 TargetIdx = 0; TargetIdx < NumTargets; ++TargetIdx)
	{
		// Add weight (on diagonal) for each effect edge and -weight for each effect pair (off-diagonal)
		// Also accumulate offsets for all effects regardless of target list
		const int32 NodeIdx = RelativeIKTargetContainer.GetNodeIndex(TargetIdx);
		FVector TargetOffset = FVector::ZeroVector;
		TArrayView<const int32> EffectEdgeNodes = RelativeIKTargetContainer.GetEffectIndices(TargetIdx);
		for (int32 EdgeNodeIdx : EffectEdgeNodes)
		{
			const FRelativeIKFrameBoneConstraint& BoneConstraint = FrameBoneConstraints[EdgeNodeIdx];
			if (FMath::IsNearlyZero(BoneConstraint.Weight))
			{
				continue;
			}
			
			// Add all diagonal weights
			for (int32 Dim=0; Dim < 3; ++Dim)
			{
				if (FMath::IsNearlyZero(BoneConstraint.WeightVec[Dim]))
				{
					continue;
				}
				
				int32 OffsetIdx = NumTargets * Dim;
				Weights(TargetIdx+OffsetIdx, TargetIdx+OffsetIdx) += BoneConstraint.Weight * BoneConstraint.WeightVec[Dim];
			}
			
			// Flip lowest bit to get the opposite edgenode index
			const int32 OtherEdgeNodeIdx = (EdgeNodeIdx ^ 0x01);
			const int32 OtherEffectNodeIdx = AttributeGraphData.EdgeNodes[OtherEdgeNodeIdx].NodeIndex;
			int32 EffectTargetIdx = RelativeIKTargetContainer.FindTargetIndex(OtherEffectNodeIdx);
			
			TargetOffset += BoneConstraint.Weight * BoneConstraint.WeightVec * BoneConstraint.Offset;
			if (EffectTargetIdx == INDEX_NONE)
			{
				continue;
			}
			
			// Off-diagonal components for targets
			for (int32 Dim=0; Dim < 3; ++Dim)
			{
				if (FMath::IsNearlyZero(BoneConstraint.WeightVec[Dim]))
				{
					continue;
				}
				
				int32 OffsetIdx = NumTargets * Dim;
				Weights(TargetIdx+OffsetIdx, EffectTargetIdx+OffsetIdx) -= BoneConstraint.Weight * BoneConstraint.WeightVec[Dim];
			}
		}
		
		for (int32 Dim=0; Dim < 3; ++Dim)
		{
			int32 OffsetIdx = NumTargets * Dim;
			Offsets(TargetIdx+OffsetIdx) += TargetOffset[Dim];
			if (AttributeGraphData.Nodes[NodeIdx].bAttachBone)
			{
				Offsets(TargetIdx+OffsetIdx) -= Settings.PropBoneRegularization*NodeDeltaData[NodeIdx].PrevPropDeltaPos[Dim];
			}
		}
		
	}
}

void FIKRetargetRelativeIKOp::BuildCoupledScaling(Eigen::MatrixXd& Weights, Eigen::MatrixXd& Offsets, const TArray<int32>& ScaleTargets)
{
	int32 NumTargets = RelativeIKTargetContainer.NumTargets();
	int32 NumScales = ScaleTargets.Num();
	const int32 ScaleOffsetIdx = 3*NumTargets;
	
	for (int32 ScaleIdx = 0; ScaleIdx < NumScales; ++ScaleIdx)
	{
		const int32 TargetIdx = ScaleTargets[ScaleIdx];
		
		// Scale-factor regularization term
		Weights(ScaleOffsetIdx+ScaleIdx, ScaleOffsetIdx+ScaleIdx) = Settings.PropScalarDamping;
		
		double TargetScaleOffset = 0.0;
		TArrayView<const int32> EffectEdgeNodes = RelativeIKTargetContainer.GetEffectIndices(TargetIdx);
		for (int32 EdgeNodeIdx : EffectEdgeNodes)
		{
			const FRelativeIKFrameBoneConstraint& BoneConstraint = FrameBoneConstraints[EdgeNodeIdx];
			if (FMath::IsNearlyZero(BoneConstraint.Weight))
			{
				continue;
			}
			
			FVector RadialOffset = BoneConstraint.Radial;
			
			for (int32 Dim=0; Dim < 3; ++Dim)
			{
				const int32 DimOffsetIdx = NumTargets * Dim;
				// Coupled submatrix diagonals (dx_i -> dy_i) = sum(w_{i,s} * r_{i,s})[d]
				Weights(ScaleOffsetIdx+ScaleIdx,DimOffsetIdx+TargetIdx) += BoneConstraint.Weight * BoneConstraint.WeightVec[Dim] * RadialOffset[Dim];
				// Scale submatrix diagonals (dy_i -> dy_i) = sum(w_{i,s} * r_{i,s}^T * r_{i,s})
				Weights(ScaleOffsetIdx+ScaleIdx,ScaleOffsetIdx+ScaleIdx) += BoneConstraint.Weight * BoneConstraint.WeightVec[Dim] * RadialOffset[Dim] * RadialOffset[Dim];
			}
			
			const int32 OtherEdgeNodeIdx = (EdgeNodeIdx ^ 0x01);
			const int32 OtherEffectNodeIdx = AttributeGraphData.EdgeNodes[OtherEdgeNodeIdx].NodeIndex;
			int32 EffectTargetIdx = RelativeIKTargetContainer.FindTargetIndex(OtherEffectNodeIdx);
			
			// Compute individual effect (x_s,y_s -> delta y_i) contributions to scale offset vector
			for (int32 Dim=0; Dim < 3; ++Dim)
			{
				// TODO: Should we include weight vec?
				TargetScaleOffset += BoneConstraint.Weight * BoneConstraint.WeightVec[Dim] * BoneConstraint.Offset[Dim] * RadialOffset[Dim];
			}
			
			if (EffectTargetIdx == INDEX_NONE)
			{
				continue;
			}
			
			int32 ScaleEffectIdx = ScaleTargets.Find(EffectTargetIdx);
			for (int32 Dim=0; Dim < 3; ++Dim)
			{
				const int32 DimOffsetIdx = NumTargets * Dim;
				// Coupled-submatrix off-diagonal (dx_s -> dy_i) = -(w_{i,s} * r_{i,s})[d]
				Weights(ScaleOffsetIdx+ScaleIdx,DimOffsetIdx+EffectTargetIdx) -= BoneConstraint.Weight * BoneConstraint.WeightVec[Dim] * RadialOffset[Dim];
				
				if (ScaleEffectIdx != INDEX_NONE)
				{
					const FRelativeIKFrameBoneConstraint& OtherBoneConstraint = FrameBoneConstraints[OtherEdgeNodeIdx];
					// NOTE: Currently rescale by attach scale at computation time
					double PartialRadialDot = RadialOffset[Dim] * OtherBoneConstraint.Radial[Dim];
					// Scale submatrix off-diagonals (dy_s -> dy_i) = -(w_{i,s} * r_{i,s}^T * r_{s,i})
					Weights(ScaleOffsetIdx+ScaleIdx, ScaleOffsetIdx+ScaleEffectIdx) -= BoneConstraint.Weight * BoneConstraint.WeightVec[Dim] * PartialRadialDot;
				}
			}
		}
		
		int32 TargetNodeIdx = RelativeIKTargetContainer.GetNodeIndex(TargetIdx);
		const double AttachScale = NodeDeltaData[TargetNodeIdx].PrevAttachScale;
		const double FixedAttachScale = NodeRuntimeData[TargetNodeIdx].FixedAttachScale;
		Offsets(ScaleOffsetIdx+ScaleIdx) += TargetScaleOffset + Settings.PropScalarDamping * (FixedAttachScale - AttachScale);
	}
}


void FIKRetargetRelativeIKOp::ApplyDeltas(FPoseOverlay& OutPoseOverlay, const TArray<FRelativeIKSolveResult>& SolveDeltas)
{
	int32 NumTargets = RelativeIKTargetContainer.NumTargets();
	
	// Setup size of SolveDeltas
	for (int32 TargetIdx = 0; TargetIdx < NumTargets; ++TargetIdx)
	{
		const FVector& BlendWeight = SolveDeltas[TargetIdx].BlendWeight;
		const FVector& PosDelta = SolveDeltas[TargetIdx].PositionDelta;
		const double ScaleDelta = SolveDeltas[TargetIdx].ScaleDelta;
		if (FMath::IsNearlyZero(BlendWeight.GetMax()))
		{
			continue;
		}
		
		int32 TargetNodeIdx = RelativeIKTargetContainer.GetNodeIndex(TargetIdx);
		ensure(TargetNodeIdx != INDEX_NONE);
		
		int32 TargetSkelIdx = NodeRuntimeData[TargetNodeIdx].TargetSkelIndex;
		ensure(TargetSkelIdx != INDEX_NONE);
		
		FIKRigGoal* TargetIKGoal = RelativeIKTargetContainer.Targets[TargetIdx].IKGoal;
		
		// Have to be a little careful here:
		// We specifically DON'T update IK goal bones earlier so we can read same base as from pair constraint setup 
		// For Props, true delta will be PrevPropDeltaPos + PosDelta. But since OutPoseOverlay is already overwritten with this PrevPropDeltaPos, just add PosDelta here is still correct.
		const FTransform& BoneTfm = OutPoseOverlay[TargetSkelIdx];
		FVector BoneLoc = BoneTfm.GetLocation();
		FVector UpdateLoc = BoneLoc + PosDelta;
		
		FVector StartLoc = BoneLoc;
		if (TargetIKGoal != nullptr)
		{
			StartLoc = GoalLocBlendCompSpace(TargetIKGoal, BoneTfm);
		}
		
		FVector GoalLoc = FMath::Lerp(StartLoc, UpdateLoc, BlendWeight);
		
		FTransform& UpdateTfm = OutPoseOverlay.OverlayTransform(TargetSkelIdx);
		UpdateTfm.SetLocation(GoalLoc);
		
		if (!FMath::IsNearlyZero(ScaleDelta))
		{
			double AttachScale = NodeDeltaData[TargetNodeIdx].PrevAttachScale + ScaleDelta;
			NodeDeltaData[TargetNodeIdx].PrevAttachScale = AttachScale;
			UpdateTfm.SetScale3D(FVector(AttachScale));
		}
	}
}
	
// Apply single/multibody pushout (pose overlay in/out)
void FIKRetargetRelativeIKOp::IntersectPushOut(FPoseOverlay& OutPoseOverlay, FIKRetargetProcessor& Processor, FDebugRelativeIKDrawInfo& DebugInfo)
{
	const UPhysicsAsset* TargetIntersectPhysicsAsset = Settings.IntersectPhysicsAssetOverride;
	if (TargetIntersectPhysicsAsset == nullptr)
	{
		// TODO: Just return instead?
		TargetIntersectPhysicsAsset = TargetPhysicsAsset;
	}
	
	const FRetargetSkeleton& TargetSkel = Processor.GetSkeleton(ERetargetSourceOrTarget::Target);
	
	// IntersectBody -> BoneIdx lookup
	TArray<int32> IntersectBodySkelIdx;
	IntersectBodySkelIdx.Reserve(Settings.IntersectBodies.Num());
	for (int32 IntersectIdx=0; IntersectIdx < Settings.IntersectBodies.Num(); ++IntersectIdx)
	{
		int32 SkelIdx = TargetSkel.FindBoneIndexByName(Settings.IntersectBodies[IntersectIdx]);
		IntersectBodySkelIdx.Add(SkelIdx);
	}
	
	// Target -> PinBoneData lookup
	TArray<int32> TargetPinIdx;
	TargetPinIdx.Reserve(RelativeIKTargetContainer.NumTargets());
	for (int32 TargetIdx=0; TargetIdx < RelativeIKTargetContainer.NumTargets(); ++TargetIdx)
	{
		int32 NodeIdx = RelativeIKTargetContainer.GetNodeIndex(TargetIdx);
		int32 TargetSkelIdx = NodeRuntimeData[NodeIdx].TargetSkelIndex;
		FName BoneName = TargetSkel.BoneNames[TargetSkelIdx];
		int32 PinDataIdx = PinBoneData.IndexOfByPredicate([BoneName](const FRelativeIKPinBoneData& Other){return Other.TargetBone == BoneName;});
		TargetPinIdx.Add(PinDataIdx);
	}
	
	// DFS vars
	TArray<int32> DfsStack;
	TArray<bool> TargetVisited;
	// Target->Glued-cluster index
	TArray<int32> TargetGlueIdx;
	// Target->physbody index (in TargetIntersectPhyAsset)
	TArray<int32> TargetCollisionIdx;
	// Array of glued-clusters (target collections)
	TArray<TArray<int32>> GluedBodies;
	
	// Depth-first search (hard threshold on "glued bodies")
	DfsStack.Reserve(RelativeIKTargetContainer.NumTargets());
	TargetVisited.Init(false, RelativeIKTargetContainer.NumTargets());
	TargetGlueIdx.Init(INDEX_NONE, RelativeIKTargetContainer.NumTargets());
	TargetCollisionIdx.Init(INDEX_NONE, RelativeIKTargetContainer.NumTargets());
	for (int32 TargetIdx = 0; TargetIdx < RelativeIKTargetContainer.NumTargets(); ++TargetIdx)
	{
		int32 TargetNodeIdx = RelativeIKTargetContainer.GetNodeIndex(TargetIdx);
		int32 TargetSkelIdx = NodeRuntimeData[TargetNodeIdx].TargetSkelIndex;
		FName TargetBoneName = TargetSkel.BoneNames[TargetSkelIdx];
		TargetCollisionIdx[TargetIdx] = TargetIntersectPhysicsAsset->FindBodyIndex(TargetBoneName); 
		
		DfsStack.Push(TargetIdx);
		while (!DfsStack.IsEmpty())
		{
			int32 CheckTargetIdx = DfsStack.Pop();
			if (TargetVisited[CheckTargetIdx])
			{
				continue;
			}
			
			// Mark visited
			TargetVisited[CheckTargetIdx] = true;
			
			// Add new glue body if not already exists
			int32& GluedBodyIdx = TargetGlueIdx[CheckTargetIdx];
			if (GluedBodyIdx == INDEX_NONE)
			{
				GluedBodyIdx = GluedBodies.Num();
				GluedBodies.AddDefaulted();
			}
			
			// Set up new glue body in dfs search
			TArray<int32>& GluedBody = GluedBodies[GluedBodyIdx];
			GluedBody.Add(CheckTargetIdx);
			
			TArrayView<const int32> EffectIndices = RelativeIKTargetContainer.GetEffectIndices(CheckTargetIdx);
			for (int32 EdgeNodeIdx : EffectIndices)
			{
				const FRelativeIKFrameBoneConstraint& BoneConstraint = FrameBoneConstraints[EdgeNodeIdx];
				if (FMath::IsNearlyZero(BoneConstraint.Weight))
				{
					continue;
				}
				
				if (BoneConstraint.SourceDist > Settings.GlueThreshold)
				{
					continue;
				}
				
				int32 OtherEdgeNodeIdx = (EdgeNodeIdx ^ 0x01);
				int32 OtherNodeIdx = AttributeGraphData.EdgeNodes[OtherEdgeNodeIdx].NodeIndex;
				int32 OtherTargetIdx = RelativeIKTargetContainer.FindTargetIndex(OtherNodeIdx);
				
				if (OtherTargetIdx == INDEX_NONE)
				{
					continue;
				}
				
				DfsStack.Push(OtherTargetIdx);
				TargetGlueIdx[OtherTargetIdx] = GluedBodyIdx;
			}
		}
	}
	
	TArray<FVector> GluedBodyDelta;
	GluedBodyDelta.SetNumZeroed(GluedBodies.Num());
	for (int32 IterCount = 0; IterCount < Settings.IntersectPushOutIter; ++IterCount)
	{
		for (int32 GlueBodyIdx=0; GlueBodyIdx < GluedBodies.Num(); ++GlueBodyIdx)
		{
			const TArray<int32>& GluedTargets = GluedBodies[GlueBodyIdx];
			FVector& IntersectDelta = GluedBodyDelta[GlueBodyIdx];
			for (int32 GlueTargetIdx : GluedTargets)
			{
				int32 TargetNodeIdx = RelativeIKTargetContainer.GetNodeIndex(GlueTargetIdx);
				int32 TargetSkelIdx = NodeRuntimeData[TargetNodeIdx].TargetSkelIndex;
				FName TargetBoneName = TargetSkel.BoneNames[TargetSkelIdx];
				const FTransform& TargetBonePose = OutPoseOverlay[TargetSkelIdx];
				
				int32 TargetCollisionBodyIdx = TargetCollisionIdx[GlueTargetIdx];
				
				bool bAttachBone = AttributeGraphData.Nodes[TargetNodeIdx].bAttachBone;
				
				FVector TargetBoneLoc = TargetBonePose.GetLocation() + IntersectDelta;
				FTransform CollisionProxyTfm = FTransform(TargetBonePose.Rotator(), TargetBoneLoc, TargetBonePose.GetScale3D());
				
				FVector UpdateDelta = FVector::ZeroVector;
				if (bAttachBone) // Props
				{
					int32 PinPropIdx = TargetPinIdx[GlueTargetIdx];
					if (PinPropIdx == INDEX_NONE)
					{
						continue;
					}
					
					const UPhysicsAsset* PropPhysicsAsset = PinBoneData[PinPropIdx].PropPhysicsAsset;
					if (!PropPhysicsAsset)
					{
						continue;
					}
					
					FTransform UpdateTfm = CollisionProxyTfm;
					const FTransform PropAttachTransform = NodeRuntimeData[TargetNodeIdx].TargetOffsetTfm;
					for (int32 PropBodyIdx=0; PropBodyIdx<PropPhysicsAsset->SkeletalBodySetups.Num(); ++PropBodyIdx)
					{
						const FKAggregateGeom* CollisionProxyAggGeom = &PropPhysicsAsset->SkeletalBodySetups[PropBodyIdx]->AggGeom;
						for (int j = 0; j < Settings.IntersectBodies.Num(); ++j)
						{
							FName BodyName = Settings.IntersectBodies[j];
							int32 BodyPoseIdx = IntersectBodySkelIdx[j];
						
							if (BodyPoseIdx == INDEX_NONE)
							{
								continue;
							}
			
							int32 BodyPhysIdx = TargetIntersectPhysicsAsset->FindBodyIndex(BodyName);
							if (BodyPhysIdx == INDEX_NONE)
							{
								continue;
							}
		
							FTransform BodyTfm = OutPoseOverlay[BodyPoseIdx];
							const FKAggregateGeom* BodyAggGeom = FPhysShapeUtils::FindBodyAggGeom(TargetIntersectPhysicsAsset, BodyName);
							if (!BodyAggGeom)
							{
								continue;
							}

							FVector DeltaDir = FVector::ZeroVector;
							double Dist = FBodyIntersectUtils::CalcIntersectionPairDelta(PropAttachTransform*UpdateTfm, CollisionProxyAggGeom, BodyTfm, BodyAggGeom, DeltaDir);
							if (Dist > 0.0)
							{
								UpdateDelta += Dist * DeltaDir;
								UpdateTfm.SetTranslation(CollisionProxyTfm.GetTranslation() + UpdateDelta);
							}
						}
					}
				}
				else if (TargetCollisionBodyIdx != INDEX_NONE)
				{
					const FKAggregateGeom* CollisionProxyAggGeom = FPhysShapeUtils::FindBodyAggGeom(TargetIntersectPhysicsAsset, TargetBoneName);
					
					FTransform UpdateTfm = CollisionProxyTfm;
					for (int j = 0; j < Settings.IntersectBodies.Num(); ++j)
					{
						FName BodyName = Settings.IntersectBodies[j];
						int32 BodyPoseIdx = IntersectBodySkelIdx[j];
						
						if (BodyPoseIdx == INDEX_NONE)
						{
							continue;
						}
			
						int32 BodyPhysIdx = TargetIntersectPhysicsAsset->FindBodyIndex(BodyName);
						if (BodyPhysIdx == INDEX_NONE)
						{
							continue;
						}

						// Check if body-target/intersect can collide
						if (!TargetIntersectPhysicsAsset->IsCollisionEnabled(TargetCollisionBodyIdx, BodyPhysIdx))
						{
							continue;
						}
			
						FTransform BodyTfm = OutPoseOverlay[BodyPoseIdx];
						const FKAggregateGeom* BodyAggGeom = FPhysShapeUtils::FindBodyAggGeom(TargetIntersectPhysicsAsset, BodyName);
						if (!BodyAggGeom)
						{
							continue;
						}

						FVector DeltaDir = FVector::ZeroVector;
						double Dist = FBodyIntersectUtils::CalcIntersectionPairDelta(UpdateTfm, CollisionProxyAggGeom, BodyTfm, BodyAggGeom, DeltaDir);
						if (Dist > 0.0)
						{
							UpdateDelta += Dist * DeltaDir;
							UpdateTfm.SetTranslation(CollisionProxyTfm.GetTranslation() + UpdateDelta);
						}
					}
				}
				
				IntersectDelta += UpdateDelta;
			}
		}
	}
	
	bool bSetGoals = !Settings.bDebugDraw || !Settings.bDryRun;
	if (bSetGoals)
	{
		for (int32 GlueBodyIdx=0; GlueBodyIdx<GluedBodies.Num(); ++GlueBodyIdx)
		{
			const TArray<int32>& GluedTargets = GluedBodies[GlueBodyIdx];
			const FVector& IntersectDelta = GluedBodyDelta[GlueBodyIdx] * Settings.IntersectOffsetScale;
			for (int32 TargetIdx: GluedTargets)
			{
				int32 NodeIdx = RelativeIKTargetContainer.GetNodeIndex(TargetIdx);
				int32 TargetSkelIdx = NodeRuntimeData[NodeIdx].TargetSkelIndex;
				
				FTransform& OutPose = OutPoseOverlay.OverlayTransform(TargetSkelIdx);
				OutPose.SetLocation(OutPose.GetLocation() + IntersectDelta);
			}
		}
	}
}

// Update IK goal targets from pose overlay
void FIKRetargetRelativeIKOp::UpdateIKGoalTargets(TArray<FIKRigGoal>& OutIKGoals, const FPoseOverlay& PoseOverlay)
{
	int32 NumTargets = RelativeIKTargetContainer.NumTargets();
	
	// Update Goals for targets w/ valid goal ref
	for (int32 TargetIdx = 0; TargetIdx < NumTargets; ++TargetIdx)
	{
		FIKRigGoal* TargetIKGoal = RelativeIKTargetContainer.Targets[TargetIdx].IKGoal;
		if (TargetIKGoal == nullptr)
		{
			continue;
		}
		
		int32 TargetNodeIdx = RelativeIKTargetContainer.GetNodeIndex(TargetIdx);
		int32 TargetSkelIdx = NodeRuntimeData[TargetNodeIdx].TargetSkelIndex;
		
		// TODO: Make sure we don't make targets (for non-enabled nodes, but probably leave them in pair list?)
		TargetIKGoal->Position = PoseOverlay[TargetSkelIdx].GetLocation();
		TargetIKGoal->PositionAlpha = 1.0;
		TargetIKGoal->PositionSpace = EIKRigGoalSpace::Component;
	}
}

FName FIKRetargetRelativeIKOp::ApplyBodyMap(FName BodyName) const
{
	if (Settings.BodyMapping.IsEmpty() || !Settings.BodyMapping.Contains(BodyName))
	{
		return BodyName;
	}

	return Settings.BodyMapping[BodyName];
}

void FIKRetargetRelativeIKOp::ResetCacheNotifyData()
{
	CacheNotifyData.CachedNotifyInfo = nullptr;
	CacheNotifyData.CachedPropNotifyInfo = nullptr;
	
	CacheNotifyData.MontageInstance = nullptr;
	CacheNotifyData.SegmentStartTime = 0.0f;
	CacheNotifyData.SegmentEndTime = 0.0f;
	CacheNotifyData.AnimSeqPlayHead = 0.0;
	
	CacheNotifyData.MeshSampleRate = 30.0;
	CacheNotifyData.PropSampleRate = 30.0;
	
	CacheNotifyData.SmoothedPoints.Reset();
}

void FIKRetargetRelativeIKOp::LoadAttribsFromNotifyData()
{
	AttributeGraphData.UID = CacheNotifyData.CachedUID;
	AttributeGraphData.Nodes.Reset();
	AttributeGraphData.Edges.Reset();
	AttributeGraphData.EdgeNodes.Reset();
	AttributeFrameData.LocalPairPts.Reset();
	
	TObjectPtr<const URelativeBodyBakeAnimNotify> BodyNotify = CacheNotifyData.CachedNotifyInfo;
	TObjectPtr<const URelativePropsBakeAnimNotify> PropNotify = CacheNotifyData.CachedPropNotifyInfo;
	
	// Keep array of node names across both prop/body setup
	TArray<FName> NodeNames;
	if (BodyNotify != nullptr)
	{
		int32 NumBones = BodyNotify->OffsetTransformsForBones.Num();
		int32 NumEdges = BodyNotify->bBodyPairsIsParentDominates.Num();
		int32 NumEdgeNodes = BodyNotify->BodyPairs.Num();
		
		TArray<double> PairSpeeds;
		int32 NumBodySamples = BodyNotify->NumSamples;
		if (Settings.AdaptiveTemporalSmoothing)
		{
			CacheNotifyData.ComputePairBoneSpeeds(PairSpeeds,
				CacheNotifyData.AnimSeqPlayHead,
				CacheNotifyData.MeshSampleRate,
				NumBodySamples,
				BodyNotify->BodyPairs); 
		}
		
		TConstArrayView<FVector3f> FramePointView = CacheNotifyData.ApplyTemporalSmoothing(
			CacheNotifyData.AnimSeqPlayHead, 
			CacheNotifyData.MeshSampleRate,
			Settings.TemporalSmoothingRadius,
			NumBodySamples, NumEdgeNodes,
			BodyNotify->BodyPairsLocalReference,
			PairSpeeds);
		
		// Setup nodes in pair graph
		NodeNames.Reserve(2*NumBones);
		AttributeGraphData.Nodes.Reserve(NumBones);
		for (const TPair<FName, FTransform>& BodyTfmPair : BodyNotify->OffsetTransformsForBones)
		{
			FName BoneName = BodyTfmPair.Key;
			if (NodeNames.Contains(BoneName))
			{
				continue;
			}
			
			NodeNames.Add(BoneName);
			FRelativeIKNodeInfo& NewNode = AttributeGraphData.Nodes.AddDefaulted_GetRef();
			NewNode.BoneName = BoneName;
			NewNode.bAttachBone = false;
			NewNode.bAllowScale = false;
			NewNode.bIsFixed = false;
			NewNode.LocalOffsetTfm = BodyTfmPair.Value;
		}
		
		// Set up edge->node data (mapping)
		AttributeGraphData.EdgeNodes.Reserve(NumEdgeNodes);
		for (int32 EdgeNodeIdx=0; EdgeNodeIdx < NumEdgeNodes; ++EdgeNodeIdx)
		{
			FName BodyPairName = BodyNotify->BodyPairs[EdgeNodeIdx];
			int32 NodeIdx = NodeNames.Find(BodyPairName);
			ensure(NodeIdx != INDEX_NONE && NodeIdx < 128);
			
			FRelativeIKEdgeNodeInfo& EdgeNode = AttributeGraphData.EdgeNodes.AddDefaulted_GetRef();
			EdgeNode.NodeIndex = static_cast<int8>(NodeIdx);
		}
		
		// Set up pair (edge) data, and per-frame data (from smoothed sampling)
		AttributeGraphData.Edges.Reserve(NumEdges);
		AttributeFrameData.LocalPairPts.Reserve(2*NumEdges);
		for (int32 BodyPairIdx=0; BodyPairIdx < NumEdges; ++BodyPairIdx)
		{
			int32 PairIdx = BodyPairIdx;
			int32 NodeIdxA = AttributeGraphData.EdgeNodes[2*PairIdx+0].NodeIndex;
			if (BodyNotify->bBodyPairsIsParentDominates[BodyPairIdx])
			{
				AttributeGraphData.Nodes[NodeIdxA].bIsFixed = true;
			}
			
			FRelativeIKPairInfo& NewEdge = AttributeGraphData.Edges.AddDefaulted_GetRef();
			NewEdge.ConstraintType = ERelativeIKNodeConstraintType::Full;
			NewEdge.PlaneNormal = FVector3f::ZeroVector;
			NewEdge.bContributeToPelvisMotion = false;
			
			AttributeFrameData.LocalPairPts.Add(FramePointView[2*BodyPairIdx+0]);
			AttributeFrameData.LocalPairPts.Add(FramePointView[2*BodyPairIdx+1]);
		}
	}
	
	if (PropNotify != nullptr)
	{
		int32 NumPropBones = PropNotify->OffsetTransformsForBones.Num();
		int32 NumEdges = PropNotify->bPropsPairsIsParentDominates.Num();
		int32 NumEdgeNodes = PropNotify->PropsPairs.Num();
		
		TArray<double> PairSpeeds;
		int32 NumPropSamples = PropNotify->NumSamples;
		if (Settings.AdaptiveTemporalSmoothing)
		{
			CacheNotifyData.ComputePairBoneSpeeds(PairSpeeds,
				CacheNotifyData.AnimSeqPlayHead,
				CacheNotifyData.PropSampleRate,
				NumPropSamples,
				PropNotify->PropsPairs); 
		}
		
		TConstArrayView<FVector3f> FramePointView = CacheNotifyData.ApplyTemporalSmoothing(
			CacheNotifyData.AnimSeqPlayHead, 
			CacheNotifyData.PropSampleRate,
			Settings.TemporalSmoothingRadius,
			NumPropSamples, NumEdgeNodes,
			PropNotify->PropsPairsLocalReference,
			PairSpeeds);
		
		// Setup nodes in pair graph
		AttributeGraphData.Nodes.Reserve(AttributeGraphData.Nodes.Num()+NumPropBones);
		for (const TPair<FName, FTransform>& BodyTfmPair : PropNotify->OffsetTransformsForBones)
		{
			FName BoneName = BodyTfmPair.Key;
			if (NodeNames.Contains(BoneName))
			{
				continue;
			}
			
			NodeNames.Add(BoneName);
			FRelativeIKNodeInfo& NewNode = AttributeGraphData.Nodes.AddDefaulted_GetRef();
			NewNode.BoneName = BoneName;
			NewNode.bAttachBone = false;
			NewNode.bAllowScale = false;
			NewNode.bIsFixed = false;
			NewNode.LocalOffsetTfm = BodyTfmPair.Value;
		}

		// Add node for floor constraint if it doesn't exist (update it otherwise)
		for (int32 EdgeNodeIdx = 0; EdgeNodeIdx < NumEdgeNodes; ++EdgeNodeIdx)
		{
			FName PropPairName = PropNotify->PropsPairs[EdgeNodeIdx];
			if (PropPairName != FName("Floor"))
			{
				continue;
			}

			int32 NodeIdx = NodeNames.Find(PropPairName);
			FRelativeIKNodeInfo* FloorNode = nullptr;
			if (NodeIdx != INDEX_NONE)
			{
				FloorNode = &AttributeGraphData.Nodes[NodeIdx];
			}
			else
			{
				NodeNames.Add(PropPairName);
				FloorNode = &AttributeGraphData.Nodes.AddDefaulted_GetRef();
			}

			FloorNode->BoneName = PropPairName;
			FloorNode->bAttachBone = false;
			FloorNode->bAllowScale = false;
			FloorNode->bIsFixed = true;
			FloorNode->LocalOffsetTfm = FTransform::Identity;
		}
		
		// Set up edge->node data (mapping)
		int32 PairOffset = AttributeGraphData.EdgeNodes.Num() / 2;
		AttributeGraphData.EdgeNodes.Reserve(AttributeGraphData.EdgeNodes.Num() + NumEdgeNodes);
		for (int32 EdgeNodeIdx=0; EdgeNodeIdx < NumEdgeNodes; ++EdgeNodeIdx)
		{
			FName PropPairName = PropNotify->PropsPairs[EdgeNodeIdx];
			int32 NodeIdx = NodeNames.Find(PropPairName);
			ensure(NodeIdx != INDEX_NONE && NodeIdx < 128);
			
			FRelativeIKEdgeNodeInfo& EdgeNode = AttributeGraphData.EdgeNodes.AddDefaulted_GetRef();
			EdgeNode.NodeIndex = static_cast<int8>(NodeIdx);
		}
		
		// Set up pair (edge) data, and per-frame data (from smoothed sampling)
		AttributeGraphData.Edges.Reserve(AttributeGraphData.Edges.Num() + NumEdges);
		AttributeFrameData.LocalPairPts.Reserve(AttributeFrameData.LocalPairPts.Num() + 2*NumEdges);
		for (int32 PropPairIdx=0; PropPairIdx < NumEdges; ++PropPairIdx)
		{
			int32 PairIdx = PropPairIdx + PairOffset;
			int32 NodeIdxA = AttributeGraphData.EdgeNodes[2*PairIdx+0].NodeIndex;
			int32 NodeIdxB = AttributeGraphData.EdgeNodes[2*PairIdx+1].NodeIndex;
			
			bool bFloorConstraint = (AttributeGraphData.Nodes[NodeIdxB].BoneName == FName("Floor"));
			
			// Set up the prop flags
			AttributeGraphData.Nodes[NodeIdxA].bAttachBone = true;
			AttributeGraphData.Nodes[NodeIdxA].bAllowScale = true;
			// AttributeGraphData.Nodes[NodeIdxA].bIsFixed = false;
			
			if (PropNotify->bPropsPairsIsParentDominates[PropPairIdx])
			{
				AttributeGraphData.Nodes[NodeIdxB].bIsFixed = true;
			}
			
			FRelativeIKPairInfo& NewEdge = AttributeGraphData.Edges.AddDefaulted_GetRef();
			NewEdge.ConstraintType = (bFloorConstraint) ? ERelativeIKNodeConstraintType::Normal : ERelativeIKNodeConstraintType::Full;
			NewEdge.PlaneNormal = (bFloorConstraint) ? FVector3f::UpVector : FVector3f::ZeroVector;
			NewEdge.bContributeToPelvisMotion = false;
			
			AttributeFrameData.LocalPairPts.Add(FramePointView[2*PropPairIdx+0]);
			AttributeFrameData.LocalPairPts.Add(FramePointView[2*PropPairIdx+1]);
		}
	}
}

void FIKRetargetRelativeIKOp::ComputeSourceBodyTransform(FRelativeBodyTransform& OutTransform, int32 NodeIdx, const FTransform& GlobalTfm, double SourceScale) const
{
	ComputeBodyTransform(
		OutTransform,
		AttributeGraphData.Nodes[NodeIdx].LocalOffsetTfm,
		GlobalTfm,
		SourceScale);
}

void FIKRetargetRelativeIKOp::ComputeTargetBodyTransform(FRelativeBodyTransform& OutTransform, int32 NodeIdx, const FTransform& GlobalTfm) const
{
	// BoneToBody composes Inverse(BodyRot) with the per-node TargetDeltaRot, applied as
	// fused FQuat multiplication (right-applied-first): a point passes through DeltaRot,
	// then Inverse(BodyRot).
	const FQuat&      DeltaRot        = NodeRuntimeData[NodeIdx].TargetDeltaRot;
	const FTransform& TargetOffsetTfm = NodeRuntimeData[NodeIdx].TargetOffsetTfm;

	const FQuat   BodyRot   = TargetOffsetTfm.GetRotation();
	const FVector BodyTrans = TargetOffsetTfm.GetTranslation();
	const FVector BodyScale = TargetOffsetTfm.GetScale3D();

	OutTransform.BoneToBody   = FTransform(BodyRot.Inverse() * DeltaRot);
	OutTransform.BodyScale    = BodyScale;
	OutTransform.BodyToGlobal = FTransform(BodyRot, BodyTrans) * GlobalTfm;
}

void FIKRetargetRelativeIKOp::ComputeNodeFeasibilityRange(FDoubleInterval& OutFeasibleRange, const FPoseOverlay& OutPoseOverlay, int32 NodeIdx, const FVector& TargetOffsetVec)
{
	OutFeasibleRange = {0.0, 1.0};
	int32 TargetBoneIdx = NodeRuntimeData[NodeIdx].TargetSkelIndex;
	int32 ChainStartIdx = NodeRuntimeData[NodeIdx].ChainStartBoneIndex;
	double ChainLength = NodeRuntimeData[NodeIdx].ChainLength;
	if (ChainStartIdx == INDEX_NONE || !OutPoseOverlay.GetBasePose().IsValidIndex(TargetBoneIdx))
	{
		return;
	}
	
	FVector BoneLoc = OutPoseOverlay[TargetBoneIdx].GetLocation();
	FVector ChainRootLoc = OutPoseOverlay[ChainStartIdx].GetLocation();
	
	double CheckRadius = FMath::Max(ChainLength + Settings.FeasibilityLengthBias, 0.0);

	FVector StartBoneLoc = BoneLoc;
	FVector EndBoneLoc = BoneLoc + TargetOffsetVec;
			
	double ChainDistStart = FVector::Distance(StartBoneLoc, ChainRootLoc);
	double ChainDistEnd = FVector::Distance(EndBoneLoc, ChainRootLoc);

	FDoubleInterval IntersectRange;
	if (FMath::Max(ChainDistStart, ChainDistEnd) <= CheckRadius)
	{
		// Whole range is feasible
		OutFeasibleRange = {0.0,1.0};
		return;
	}

	// If valid intersect: Sphere intersection range (return clamped to line segment) 
	// No valid intersect: Closest point to sphere (return clamped to line segment)
	CalcLineSphereIntersect(IntersectRange, ChainRootLoc, CheckRadius, StartBoneLoc, EndBoneLoc);
	OutFeasibleRange = {FMath::Clamp(IntersectRange.Min, 0.0,1.0), FMath::Clamp(IntersectRange.Max, 0.0,1.0)};
}

bool FIKRetargetRelativeIKOp::CalcLineSphereIntersect(FDoubleInterval& OutRange, const FVector& Center, double Radius, const FVector& StartPoint, const FVector& EndPoint)
{
	// NOTE: This function assumes two intersection points and returns valid positive ratios along line from start point, false if invalid/no intersection
	// Used for getting the endpoints of feasible range
	FVector LineVec = EndPoint - StartPoint;
	FVector LocPt = StartPoint - Center;

	double a = LineVec.SquaredLength();
	double b = FVector::DotProduct(LineVec, LocPt);
	double c = LocPt.SquaredLength() - Radius*Radius;
	if (LineVec.IsNearlyZero())
	{
		// Line is ill-defined, use midpoint
		OutRange = {0.5,0.5};
		return false;
	}
	
	if (b*b - a*c < 0.0)
	{
		// No intersection, return closest point on line (clamped to line segment outside this function)
		OutRange = {-b/a, -b/a};
		return false;
	}
	
	double B = FMath::Sqrt(b*b - a*c);
	double MaxRange = (-b + B) / a;
	double MinRange = (-b - B) / a;
	OutRange = {MinRange, MaxRange};

	return true;
}

FVector FIKRetargetRelativeIKOp::GoalLocBlendCompSpace(const FIKRigGoal* Goal, const FTransform& BoneTfm) const
{
	if (!Goal->bEnabled)
	{
		return BoneTfm.GetLocation();
	}

	switch (Goal->PositionSpace)
	{
		// FIXME: Should alwasy be comp-space now
		case EIKRigGoalSpace::Additive:
		{
			return FMath::Lerp(FVector::ZeroVector, Goal->Position, Goal->PositionAlpha) + BoneTfm.GetLocation();
		}
		case EIKRigGoalSpace::Component:
		{
			return FMath::Lerp(BoneTfm.GetLocation(), Goal->Position, Goal->PositionAlpha);
		}
		case EIKRigGoalSpace::World:
		default:
		{
			// We assume no World-space goals will be set using retarget stack
		}
	}

	return BoneTfm.GetLocation();
}

double FIKRetargetRelativeIKOp::GetDistanceWeight(EDistanceWeightMode DistanceWeightMode, double Distance, double DistThreshold, double DistHalfPointLambda)
{
	switch (DistanceWeightMode)
	{
	case EDistanceWeightMode::Linear:
		return RationalSmoothStepdown<1>(Distance, DistThreshold, DistHalfPointLambda);
	case EDistanceWeightMode::Quadratic:
		return RationalSmoothStepdown<2>(Distance, DistThreshold, DistHalfPointLambda);
	case EDistanceWeightMode::Cubic:
		return RationalSmoothStepdown<3>(Distance, DistThreshold, DistHalfPointLambda);
	case EDistanceWeightMode::Quartic:
		return RationalSmoothStepdown<4>(Distance, DistThreshold, DistHalfPointLambda);
	default: 
		if (Distance > DistThreshold)
		{
			return 0.;
		}
		return 1.;
	}
	
}

void FIKRetargetRelativeIKOp::InitializeBoneChainInfo(const FIKRetargetProcessor& InProcessor, const FIKRetargetRunIKRigOp* ParentRigOp)
{
	CacheBoneChains.Reset();

	// TODO: This is a reinit case from parent (need to handle appropriately)
	// Cache resolved chains in target map by goal bone
	TArray<FName> RequiredChains = ParentRigOp->GetRequiredTargetChains();
	const FRetargeterBoneChains& RetargetBoneChains = InProcessor.GetBoneChains();
	
	for (FName Chain : RequiredChains)
	{
		const FResolvedBoneChain* BoneChain = RetargetBoneChains.GetResolvedBoneChainByName(Chain, ERetargetSourceOrTarget::Target, ParentRigOp->Settings.IKRigAsset);
		if (!BoneChain)
		{
			continue;
		}

		CacheBoneChains.Emplace(BoneChain->EndBone, BoneChain);
	}
}

void FIKRetargetRelativeIKOp::InitializeSkelInfo(const FRetargetSkeleton& InSourceSkeleton, const FTargetSkeleton& InTargetSkeleton)
{
	SourceInitPose = InSourceSkeleton.RetargetPoses.FindRetargetPoseByName(InSourceSkeleton.RetargetPoses.CurrentRetargetPoseName);
	TargetInitPose = InTargetSkeleton.RetargetPoses.FindRetargetPoseByName(InTargetSkeleton.RetargetPoses.CurrentRetargetPoseName);
	
	if (!SourceInitPose || !TargetInitPose)
	{
		SourceInitPose = nullptr;
		TargetInitPose = nullptr;
	}
}


void FIKRetargetRelativeIKOp::OnAddedToStack(const UIKRetargeter* InRetargetAsset, const FIKRetargetOpBase* InParentOp)
{
}

FIKRetargetOpSettingsBase* FIKRetargetRelativeIKOp::GetSettings()
{
	return &Settings;
}

const UScriptStruct* FIKRetargetRelativeIKOp::GetSettingsType() const
{
	return FIKRetargetRelativeIKOpSettings::StaticStruct();
}

const UScriptStruct* FIKRetargetRelativeIKOp::GetType() const
{
	return FIKRetargetRelativeIKOp::StaticStruct();
}

const UScriptStruct* FIKRetargetRelativeIKOp::GetParentOpType() const
{
	return FIKRetargetRunIKRigOp::StaticStruct();
}

void FIKRetargetRelativeIKOp::OnParentReinitPropertyEdited(const FIKRetargetOpBase& InParentOp, const FPropertyChangedEvent* InPropertyChangedEvent)
{
}

FIKRetargetRelativeIKOpSettings UIKRetargetRelativeIKController::GetSettings()
{
	if (!HasOpSettings(TEXT("GetSettings")))
	{
		return {};
	}
	return *reinterpret_cast<FIKRetargetRelativeIKOpSettings*>(OpSettingsToControl);
}

void UIKRetargetRelativeIKController::SetSettings(FIKRetargetRelativeIKOpSettings InSettings)
{
	if (!HasOpSettings(TEXT("SetSettings")))
	{
		return;
	}
	ApplySettings(TEXT("SetSettings"), FIKRetargetRelativeIKOpSettings::StaticStruct(), InSettings);
}

#if WITH_EDITOR

void FIKRetargetRelativeIKOp::UpdateFromAnimSequence(UAnimSequence* Sequence, float FrameTime)
{
	CacheNotifyData.UpdateAnimPlayhead(FrameTime);
	CacheNotifyData.UpdateAnimSeqData(Sequence);
}

FCriticalSection FIKRetargetRelativeIKOp::DebugDataMutex;

void FIKRetargetRelativeIKOp::DebugDraw(
	FPrimitiveDrawInterface* InPDI,
	const FTransform& InSourceTransform,
	const FTransform& InComponentTransform,
	const double InComponentScale,
	const FIKRetargetDebugDrawState& InEditorState) const
{
	if (!Settings.bDebugDraw)
	{
		return;
	}
	
	FScopeLock ScopeLock(&DebugDataMutex);
	if (Settings.bDebugDrawBodyPairs)
	{
		// Draw Source body pairs
		DebugDrawBodyPairs(InPDI, InSourceTransform, 1.0, DebugDrawInfo.SourcePairVerts);

		// Draw target body pairs (Possibly with "full" retarget space display)
		DebugDrawBodyPairs(InPDI, InComponentTransform, InComponentScale, DebugDrawInfo.TargetPairVerts, true);
	}
	
	if (Settings.bDebugDrawPhysicsBodies)
	{
		if (Settings.TargetPhysicsAssetOverride)
		{
			// TODO: if only bake source transforms instead of PA, this source draw is meaningless
			DebugDrawBodies(InPDI, InSourceTransform, 1.0, Settings.TargetPhysicsAssetOverride, DebugDrawInfo.SourceBodyInfo, true);
			DebugDrawBodies(InPDI, InComponentTransform, InComponentScale, Settings.TargetPhysicsAssetOverride, DebugDrawInfo.TargetBodyInfo, false);
		}
	}
	
	if (Settings.bDebugDrawBodyTransforms)
	{
		DebugDrawBodyCoords(InPDI, InSourceTransform, 1.0, DebugDrawInfo.SourceTfmInfo);
		DebugDrawBodyCoords(InPDI, InComponentTransform, InComponentScale,  DebugDrawInfo.TargetTfmInfo);
	}

	if (Settings.bDebugDrawRetargetVertAverages)
	{
		// Show retarget contribution average with offsets
		DebugDrawPairVertRetarget(InPDI, InComponentTransform, InComponentScale, DebugDrawInfo.PairRetargetInfo);
	}

	if (Settings.bDebugDrawGoalContributions)
	{
		// Show IK Goals (and contribs)
		DebugDrawGoalContributions(InPDI, InComponentTransform, InComponentScale, DebugDrawInfo.TargetGoals);
	}
}

void FIKRetargetRelativeIKOp::DebugDrawBodyPairs(FPrimitiveDrawInterface* InPDI, const FTransform& BaseTransform, double Scale, const TArray<FDebugDrawBodyPair>& BodyPairs, bool bTargetPoseOverride) const
{
	const float MaxScale = 1.0f;
	const float MarkerSize = FMath::Min(MaxScale, static_cast<float>(Scale));
	for (const FDebugDrawBodyPair& Pair : BodyPairs)
	{
		float Scalar = FMath::Clamp((float)Pair.Weight, 0.f, 1.f);
		if (FMath::IsNearlyZero(Scalar))
		{
			continue;
		}
		
		bool bIsFloorConstraint = (AttributeGraphData.Nodes[Pair.NodeIdxB].BoneName == FName("Floor"));
		FTransform TargetBoneTfmA = FTransform::Identity;
		FTransform TargetBoneTfmB = FTransform::Identity;
		if (bTargetPoseOverride)
		{
			int32 TargetBoneIdxA = NodeRuntimeData[Pair.NodeIdxA].TargetSkelIndex;
			int32 TargetBoneIdxB = NodeRuntimeData[Pair.NodeIdxB].TargetSkelIndex;
		
			if (TargetBoneIdxA == INDEX_NONE || TargetBoneIdxB == INDEX_NONE)
			{
				continue;
			}
			
			// Get valid transforms for bones (can have "global" bone => identity transform)
			TargetBoneTfmA = TargetPoseOverlay.IsValidIndex(TargetBoneIdxA) ? TargetPoseOverlay[TargetBoneIdxA] : FTransform::Identity;
			TargetBoneTfmB = TargetPoseOverlay.IsValidIndex(TargetBoneIdxB) ? TargetPoseOverlay[TargetBoneIdxB] : FTransform::Identity;
		}
		
		// FTransform TfmBodyA_A = FTransform(Pair.PosA_A) * BaseTransform;
		// FTransform TfmBodyB_B = FTransform(Pair.PosB_B) * BaseTransform;
		FTransform TfmBodyA_A = FTransform(Pair.PosA_A) * TargetBoneTfmA * BaseTransform;
		FTransform TfmBodyB_B = FTransform(Pair.PosB_B) * TargetBoneTfmB * BaseTransform;
		if (bIsFloorConstraint)
		{
			FVector PosA_A = TfmBodyA_A.GetLocation();
			FVector PosB_B = TfmBodyB_B.GetLocation();
			TfmBodyB_B.SetLocation(FVector(PosA_A[0], PosA_A[1], PosB_B[2]));
		}
		
		if (TfmBodyA_A.ContainsNaN() || TfmBodyB_B.ContainsNaN())
		{
			continue;
		}
		
		IKRigDebugRendering::DrawWireCube(InPDI, TfmBodyA_A, FLinearColor::Blue*Scalar,MarkerSize,MarkerSize);
		IKRigDebugRendering::DrawWireCube(InPDI, TfmBodyB_B, FLinearColor::Red*Scalar,MarkerSize,MarkerSize);

		// Possibly draw full retarget debug info
		if (Pair.bFullPos)
		{
			FTransform TfmBodyA_B = FTransform(Pair.PosA_B) * TargetBoneTfmA * BaseTransform;
			FTransform TfmBodyB_A = FTransform(Pair.PosB_A) * TargetBoneTfmB * BaseTransform;
			if (bIsFloorConstraint)
			{
				FVector PosA_A = TfmBodyA_A.GetLocation();
				FVector PosB_B = TfmBodyB_B.GetLocation();
				TfmBodyA_B.SetLocation(PosA_A);
				TfmBodyB_A.SetLocation(PosB_B);
			}

			IKRigDebugRendering::DrawWireCube(InPDI, TfmBodyA_B, FLinearColor::Black,MarkerSize,MarkerSize);
			IKRigDebugRendering::DrawWireCube(InPDI, TfmBodyB_A, FLinearColor::Yellow,MarkerSize,MarkerSize);

			// Draw direct relationships between bodies in retargeted A/B spaces
			DrawDashedLine(InPDI, TfmBodyA_A.GetLocation(), TfmBodyB_A.GetLocation(), FLinearColor::Black, 1, SDPG_Foreground);
			DrawDashedLine(InPDI, TfmBodyA_B.GetLocation(), TfmBodyB_B.GetLocation(), FLinearColor::Black, 1, SDPG_Foreground);

			// Yellow line showing difference between body A in A-retarget/B-retarget
			DrawDashedLine(InPDI, TfmBodyA_A.GetLocation(), TfmBodyA_B.GetLocation(), FLinearColor::Yellow, 1, SDPG_Foreground);
			// Red line showing difference between body B in A-retarget/B-retarget
			DrawDashedLine(InPDI, TfmBodyB_A.GetLocation(), TfmBodyB_B.GetLocation(), FLinearColor::Red, 1, SDPG_Foreground);
		}
		else
		{
			DrawDashedLine(InPDI, TfmBodyA_A.GetLocation(), TfmBodyB_B.GetLocation(), FLinearColor::Black, 1, SDPG_Foreground);
		}
	}
}

void FIKRetargetRelativeIKOp::DebugDrawGoalContributions(FPrimitiveDrawInterface* InPDI, const FTransform& BaseTransform, double Scale, const TArray<FDebugDrawTargetGoal>& GoalInfoLis) const
{
	// Show IK Goals (and contribs)
	const float MaxScale = 1.0f;
	const float MarkerSize = FMath::Min(MaxScale, static_cast<float>(Scale));
	for (const FDebugDrawTargetGoal& Goal : GoalInfoLis)
	{
		FTransform GoalTfm = FTransform(Goal.Goal) * BaseTransform;
		FVector GoalPoint = GoalTfm.GetTranslation();
		for (const FVector& v: Goal.PairTargets)
		{
			FTransform ContribTfm = FTransform(v) * BaseTransform;
			FVector ContribPt = ContribTfm.GetTranslation();
			DrawDashedLine(InPDI, ContribPt, GoalPoint, FLinearColor::Red, 1, SDPG_Foreground);
			IKRigDebugRendering::DrawWireCube(InPDI, ContribTfm, FLinearColor::White,MarkerSize,MarkerSize);
		}
		IKRigDebugRendering::DrawWireCube(InPDI, GoalTfm, FLinearColor::Yellow,MarkerSize,MarkerSize);
	}
}

void FIKRetargetRelativeIKOp::DebugDrawPairVertRetarget(FPrimitiveDrawInterface* InPDI, const FTransform& BaseTransform, double Scale, const TArray<FDebugRelativeTargetPairSpace>& RetargetPairList) const
{
	const float MaxScale = 1.0f;
	const float MarkerSize = 0.5f * FMath::Min(MaxScale, static_cast<float>(Scale));
	for (const FDebugRelativeTargetPairSpace& Info : RetargetPairList)
	{
		FTransform V1Tfm = FTransform(Info.PairRangeStart) * BaseTransform;
		FTransform V2Tfm = FTransform(Info.PairRangeEnd) * BaseTransform;
		IKRigDebugRendering::DrawWireCube(InPDI, V1Tfm, FLinearColor::Red,MarkerSize,MarkerSize);
		IKRigDebugRendering::DrawWireCube(InPDI, V2Tfm, FLinearColor::Red,MarkerSize,MarkerSize);

		FVector V1 = V1Tfm.GetTranslation();
		FVector V2 = V2Tfm.GetTranslation();
		// DrawDashedLine(InPDI, VBone, V1, FLinearColor::Yellow, 1, SDPG_Foreground);
		// DrawDashedLine(InPDI, VBone, V2, FLinearColor::Yellow, 1, SDPG_Foreground);
		DrawDashedLine(InPDI, V1, V2, FLinearColor::Black, 1, SDPG_Foreground);

		FVector PairTargetV = FMath::Lerp(Info.PairRangeStart, Info.PairRangeEnd, Info.TargetAlpha);
		FTransform VAvgTfm = FTransform(PairTargetV) * BaseTransform;
		IKRigDebugRendering::DrawWireCube(InPDI, VAvgTfm, FLinearColor::Gray,MarkerSize,MarkerSize);

		FVector FeasibleMinV =  FMath::Lerp(Info.PairRangeStart, Info.PairRangeEnd, Info.FeasibleRange.Min);
		FTransform VMinTfm = FTransform(FeasibleMinV) * BaseTransform;
		IKRigDebugRendering::DrawWireCube(InPDI, VMinTfm, FLinearColor::Yellow,MarkerSize,MarkerSize);

		FVector FeasibleMaxV =  FMath::Lerp(Info.PairRangeStart, Info.PairRangeEnd, Info.FeasibleRange.Max);
		FTransform VMaxTfm = FTransform(FeasibleMaxV) * BaseTransform;
		IKRigDebugRendering::DrawWireCube(InPDI, VMaxTfm, FLinearColor::Green,MarkerSize,MarkerSize);
		// DrawDashedLine(InPDI, VOffset, VOffset + t.Get<3>(), FLinearColor::Black, 1, SDPG_Foreground);
	}
}

void FIKRetargetRelativeIKOp::DebugDrawBodies(FPrimitiveDrawInterface* InPDI, const FTransform& BaseTransform, double Scale, UPhysicsAsset* PhysAsset, const TArray<FDebugDrawBodyInfo>& PhysBodies, bool TargetPAForSource) const
{
	for (const FDebugDrawBodyInfo& BodyInfo : PhysBodies)
	{
		FName TargetBodyName = TargetPAForSource? ApplyBodyMap(BodyInfo.BodyName) : BodyInfo.BodyName;
		const FKShapeElem* ShapeElem = FRelativeBodyPhysHelpers::FindBodyShape(PhysAsset, TargetBodyName);
		if (!ShapeElem)
		{
			continue;
		}
		
		FTransform CompTfm = BodyInfo.BoneTfm * BaseTransform;
		if (TargetPAForSource)
		{
			FTransform TargetShapeTfm = ShapeElem->GetTransform();
			FTransform SourceShapeTfm = BodyInfo.RetargetTfm;
			SourceShapeTfm.RemoveScaling();
			
			FVector PhysScale = FRelativeBodyPhysHelpers::CalcReferenceShapeScale3D(ShapeElem);
			CompTfm = TargetShapeTfm.Inverse() * SourceShapeTfm * CompTfm;
			CompTfm.SetScale3D(BodyInfo.RetargetTfm.GetScale3D() / PhysScale);
		}

		// Draw physics body
		if (DebugDrawInfo.TargetDomainBones.Contains(TargetBodyName))
		{
			DebugDrawPhysBody(InPDI, CompTfm, Scale * BodyInfo.Scale, ShapeElem, FLinearColor::Black);
		}
		else
		{
			DebugDrawPhysBody(InPDI, CompTfm, Scale * BodyInfo.Scale, ShapeElem, FLinearColor::Gray);
		}
	}
}

void FIKRetargetRelativeIKOp::DebugDrawPhysBody(FPrimitiveDrawInterface* InPDI, const FTransform& ParentTransform, double Scale, const FKShapeElem* ShapeElem, const FLinearColor& Color) const
{
	FVector AbsBodyScale = (ParentTransform.GetScale3D() * Scale).GetAbs();
	FTransform ParentTransformNoScale(ParentTransform);
	ParentTransformNoScale.RemoveScaling();
	FTransform BodyFrame = ShapeElem->GetTransform() * ParentTransformNoScale;

	const FVector Translation = BodyFrame.GetLocation();
	const FVector UnitXAxis = BodyFrame.GetUnitAxis( EAxis::X );
	const FVector UnitYAxis = BodyFrame.GetUnitAxis( EAxis::Y );
	const FVector UnitZAxis = BodyFrame.GetUnitAxis( EAxis::Z );

	
	switch (ShapeElem->GetShapeType())
	{
	case EAggCollisionShape::Box:
		{
			const FKBoxElem* BoxElem = static_cast<const FKBoxElem*>(ShapeElem);
			const FVector Extent = 0.5 * FVector(BoxElem->X, BoxElem->Y, BoxElem->Z) * AbsBodyScale;
			DrawOrientedWireBox(InPDI, Translation, UnitXAxis, UnitYAxis, UnitZAxis, Extent, Color, SDPG_Foreground);
			return;
		}
	case EAggCollisionShape::Sphyl:
		{
			const FKSphylElem* CapsuleElem = static_cast<const FKSphylElem*>(ShapeElem);
			const double Radius =CapsuleElem->GetScaledRadius(AbsBodyScale);
			const double HalfHeight = CapsuleElem->GetScaledHalfLength(AbsBodyScale);
			DrawWireCapsule(InPDI, Translation, UnitXAxis, UnitYAxis, UnitZAxis, Color,
						Radius, HalfHeight,25, SDPG_Foreground, 0, 1.0);
			return;
		}
	case EAggCollisionShape::Sphere:
		{
			const FKSphereElem* SphereElem = static_cast<const FKSphereElem*>(ShapeElem);
			const double Radius = SphereElem->Radius * AbsBodyScale.GetMin();
			DrawWireSphere(InPDI, Translation, Color, Radius, 25, SDPG_Foreground);
			return;
		}
	default:
		return;
	}
}


void FIKRetargetRelativeIKOp::DebugDrawBodyCoords(FPrimitiveDrawInterface* InPDI, const FTransform& BaseTransform, double Scale, const TArray<FDebugBodyTfmInfo>& BodyTfms) const
{
	// Stop scale from making coords too large
	const float MaxScale = 1.0f;
	const float CoordSize = 10.0f * FMath::Min(MaxScale, static_cast<float>(Scale));
	const float CoordThickness = 0.5f * FMath::Min(MaxScale, static_cast<float>(Scale));

	for (const FDebugBodyTfmInfo& BodyTfm : BodyTfms)
	{

		FVector StartV = BaseTransform.TransformPosition(BodyTfm.Center);
		FVector CoordX = BaseTransform.TransformPosition(BodyTfm.TfmX);
		FVector CoordY = BaseTransform.TransformPosition(BodyTfm.TfmY);
		FVector CoordZ = BaseTransform.TransformPosition(BodyTfm.TfmZ);
		
		InPDI->DrawLine(StartV, CoordX, FLinearColor::Red, SDPG_Foreground, CoordThickness);
		InPDI->DrawLine(StartV, CoordY, FLinearColor::Green, SDPG_Foreground, CoordThickness);
		InPDI->DrawLine(StartV, CoordZ, FLinearColor::Blue, SDPG_Foreground, CoordThickness);
	}
}

void FIKRetargetRelativeIKOp::UpdateDebugInfo(
	double SourceScale,
	const FIKRetargetProcessor& Processor,
	const TArray<FTransform>& SourcePose,
	const FPoseOverlay& OutPoseOverlay,
	const FDebugRelativeIKDrawInfo& LocalDebugInfo)
{
	if (!Settings.bDebugDraw)
	{
		return;
	}
	
	FScopeLock ScopeLock(&DebugDataMutex);
	
	const FRetargetSkeleton& SourceSkel = Processor.GetSkeleton(ERetargetSourceOrTarget::Source);
	const FRetargetSkeleton& TargetSkel = Processor.GetSkeleton(ERetargetSourceOrTarget::Target);
	
	DebugDrawInfo.TargetGoals = LocalDebugInfo.TargetGoals;
	DebugDrawInfo.PairRetargetInfo = LocalDebugInfo.PairRetargetInfo;
	DebugDrawInfo.SourcePairVerts = LocalDebugInfo.SourcePairVerts;
	DebugDrawInfo.TargetPairVerts = LocalDebugInfo.TargetPairVerts;
	
	DebugDrawInfo.TargetDomainBones.Reset(AttributeGraphData.Nodes.Num());
	for (int NodeIdx=0; NodeIdx < AttributeGraphData.Nodes.Num(); ++NodeIdx)
	{
		if(AttributeGraphData.Nodes[NodeIdx].bIsFixed && !AttributeGraphData.Nodes[NodeIdx].bAttachBone)
		{
			FName DomainBody = ApplyBodyMap(AttributeGraphData.Nodes[NodeIdx].BoneName);
			DebugDrawInfo.TargetDomainBones.AddUnique(DomainBody);
		}
	}

	// Cache debug info for source/target bodies
	DebugDrawInfo.SourceBodyInfo.Reset(AttributeGraphData.Nodes.Num());
	DebugDrawInfo.TargetBodyInfo.Reset(AttributeGraphData.Nodes.Num());
	for (int NodeIdx = 0; NodeIdx < NodeRuntimeData.Num(); ++NodeIdx)
	{
		int SourceBoneIdx = NodeRuntimeData[NodeIdx].SourceSkelIndex;
		int TargetBoneIdx = NodeRuntimeData[NodeIdx].TargetSkelIndex;
		
		if (SourceSkel.BoneNames.IsValidIndex(SourceBoneIdx))
		{
			FName SourceBone = SourceSkel.BoneNames[SourceBoneIdx];
			const FTransform& OffsetTfm = AttributeGraphData.Nodes[NodeIdx].LocalOffsetTfm;
			// Need to apply source-scale to bodies since it's directly applied to translations only in source pose
			FTransform SourceScaleTfm{FQuat::Identity, FVector::ZeroVector, FVector(SourceScale)};
			DebugDrawInfo.SourceBodyInfo.Emplace(SourceBone, SourceScale, SourceScaleTfm*SourcePose[SourceBoneIdx], OffsetTfm);
		}
		
		if (TargetSkel.BoneNames.IsValidIndex(TargetBoneIdx))
		{
			FName TargetBone = TargetSkel.BoneNames[TargetBoneIdx];
			const FTransform& TargetTfm = (Settings.bDryRun) ? OutPoseOverlay.GetBasePose()[TargetBoneIdx] : OutPoseOverlay[TargetBoneIdx];
			DebugDrawInfo.TargetBodyInfo.Emplace(TargetBone, 1.0, TargetTfm, FTransform::Identity);
		}
	}

	DebugDrawInfo.SourceTfmInfo.Reset(AttributeGraphData.Nodes.Num());
	DebugDrawInfo.TargetTfmInfo.Reset(AttributeGraphData.Nodes.Num());
	for (int NodeIdx = 0; NodeIdx < NodeRuntimeData.Num(); ++NodeIdx)
	{
		int SourceBoneIdx = NodeRuntimeData[NodeIdx].SourceSkelIndex;
		int TargetBoneIdx = NodeRuntimeData[NodeIdx].TargetSkelIndex;
		
		if (SourceSkel.BoneNames.IsValidIndex(SourceBoneIdx))
		{
			FRelativeBodyTransform SourceFullTfm;
			FTransform SourceBodyRot(AttributeGraphData.Nodes[NodeIdx].LocalOffsetTfm.GetRotation());
			ComputeSourceBodyTransform(SourceFullTfm, NodeIdx, SourcePose[SourceBoneIdx], SourceScale);

			FVector SourceBodyCenter = ApplyBodyTransform(SourceFullTfm, FVector::ZeroVector);
			FVector SourceBodyX = ApplyBodyTransform(SourceFullTfm, SourceBodyRot.GetUnitAxis(EAxis::X));
			FVector SourceBodyY = ApplyBodyTransform(SourceFullTfm, SourceBodyRot.GetUnitAxis(EAxis::Y));
			FVector SourceBodyZ = ApplyBodyTransform(SourceFullTfm, SourceBodyRot.GetUnitAxis(EAxis::Z));
		
			DebugDrawInfo.SourceTfmInfo.Emplace(SourceBodyCenter, SourceBodyX, SourceBodyY, SourceBodyZ);
		}

		if (TargetSkel.BoneNames.IsValidIndex(TargetBoneIdx))
		{
			FRelativeBodyTransform TargetFullTfm;
			FTransform SourceBodyRot(AttributeGraphData.Nodes[NodeIdx].LocalOffsetTfm.GetRotation());
			// TODO: Decide whether to show updated (or base) pose
			const FTransform& BaseTargetTfm = OutPoseOverlay.GetBasePose()[TargetBoneIdx];
			ComputeTargetBodyTransform(TargetFullTfm, NodeIdx, BaseTargetTfm);

			FVector TargetBodyCenter = ApplyBodyTransform(TargetFullTfm, FVector::ZeroVector);
			FVector TargetBodyX = ApplyBodyTransform(TargetFullTfm, SourceBodyRot.GetUnitAxis(EAxis::X));
			FVector TargetBodyY = ApplyBodyTransform(TargetFullTfm, SourceBodyRot.GetUnitAxis(EAxis::Y));
			FVector TargetBodyZ = ApplyBodyTransform(TargetFullTfm, SourceBodyRot.GetUnitAxis(EAxis::Z));
		
			DebugDrawInfo.TargetTfmInfo.Emplace(TargetBodyCenter, TargetBodyX, TargetBodyY, TargetBodyZ);
		}
	}
}

void FIKRetargetRelativeIKOp::ResetDebugInfo()
{
	FScopeLock ScopeLock(&DebugDataMutex);
	
	DebugDrawInfo.SourcePairVerts.Reset();
	DebugDrawInfo.TargetPairVerts.Reset();
	
	DebugDrawInfo.SourceBodyInfo.Reset();
	DebugDrawInfo.TargetBodyInfo.Reset();

	DebugDrawInfo.SourceTfmInfo.Reset();
	DebugDrawInfo.TargetTfmInfo.Reset();
	
	DebugDrawInfo.PairRetargetInfo.Reset();
	DebugDrawInfo.TargetGoals.Reset();
}

#endif //WITH_EDITOR

#undef LOCTEXT_NAMESPACE
