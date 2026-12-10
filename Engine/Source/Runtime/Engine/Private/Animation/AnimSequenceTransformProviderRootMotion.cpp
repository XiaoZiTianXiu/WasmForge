// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimSequenceTransformProviderData.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimSequenceTrackRootMotion.h"
#include "Animation/BlendProfile.h"
#include "Animation/MirrorDataTable.h"
#include "Animation/Skeleton.h"
#include "Async/ParallelFor.h"
#include "Engine/SkinnedAsset.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "Skinning/AnimSequenceTransformProviderCommon.h"

CSV_DEFINE_CATEGORY(AnimSequenceTransformProvider, true);

void UAnimSequenceTransformProviderDataInstance::BuildRootMotionState()
{
	if (!RootMotionState)
	{
		return;
	}

	FAnimSequenceRootMotionState& State = *RootMotionState;
	State.MirrorAxis = (CanMirror() && MirrorDataTable) ? MirrorDataTable->MirrorAxis.GetValue() : EAxis::None;
	State.Slots.Reset();
	State.PendingSlots.Reset();
	for (int32 SlotIndex = 0; SlotIndex < Sequences.Num(); ++SlotIndex)
	{
		UpdateRootMotionSlot(SlotIndex);
	}

	const USkeleton* Skeleton = SkinnedAsset ? SkinnedAsset->GetSkeleton() : nullptr;
	State.LayerRootWeights.SetNum(Layers.Num());
	for (int32 LayerIndex = 0; LayerIndex < Layers.Num(); ++LayerIndex)
	{
		const FAnimSequenceTransformProviderLayer& Layer = Layers[LayerIndex];
		if (Layer.BlendMode == EAnimSequenceTransformProviderLayerBlendMode::Additive)
		{
			State.LayerRootWeights[LayerIndex] = 0.0f;
			continue;
		}

		float RootMask = 1.0f;
		if (!Layer.BoneMaskProfileName.IsNone() && Skeleton)
		{
			const UBlendProfile* BlendProfile = const_cast<USkeleton*>(Skeleton)->GetBlendProfile(Layer.BoneMaskProfileName);
			if (BlendProfile && BlendProfile->GetMode() == EBlendProfileMode::BlendMask)
			{
				RootMask = FMath::Clamp(BlendProfile->GetBoneBlendScale(0), 0.0f, 1.0f);
			}
		}
		State.LayerRootWeights[LayerIndex] = RootMask * FMath::Clamp(Layer.RootMotionWeight, 0.0f, 1.0f);
	}
}

void UAnimSequenceTransformProviderDataInstance::UpdateRootMotionSlot(int32 SlotIndex)
{
	if (!RootMotionState)
	{
		return;
	}

	FAnimSequenceRootMotionState& State = *RootMotionState;
	if (State.Slots.Num() <= SlotIndex)
	{
		State.Slots.SetNum(SlotIndex + 1);
	}
	State.PendingSlots.Remove(SlotIndex);

	UE::AnimSequenceTrack::FRootMotionSlot& Slot = State.Slots[SlotIndex];
	Slot = UE::AnimSequenceTrack::FRootMotionSlot();
	if (!Sequences.IsValidIndex(SlotIndex))
	{
		return;
	}

	const FAnimSequenceTransformProviderSequence& Entry = Sequences[SlotIndex];
	const UAnimSequence* Sequence = IsSequenceValid(SlotIndex) ? Entry.Sequence.Get() : nullptr;
	Slot.PlayLength = GetSequencePlayLength(SlotIndex);
	Slot.bMirrored = Entry.bMirrored && State.MirrorAxis != EAxis::None;

	if (!Sequence || !Sequence->HasRootMotion() || Entry.RootMotionMode != EAnimSequenceRootMotionMode::RefPose)
	{
		return;
	}

	if (FAnimSequenceRootTrackCache::Get().FindOrBake(*Sequence, Slot.Track) == FAnimSequenceRootTrackCache::EResult::Pending)
	{
		State.PendingSlots.Add(SlotIndex);
	}
}

void UAnimSequenceTransformProviderDataInstance::RetryPendingRootMotionSlots()
{
	const TArray<int32> PendingSlots = MoveTemp(RootMotionState->PendingSlots);
	for (const int32 SlotIndex : PendingSlots)
	{
		UpdateRootMotionSlot(SlotIndex);
	}
}

FTransform UAnimSequenceTransformProviderDataInstance::EvaluateTrackRootMotion(int32 TrackIndex, double AnchorTime, double EndTime) const
{
	const FAnimSequenceRootMotionState& State = *RootMotionState;
	const UE::AnimSequenceTrack::FRootMotionContext Context = State.MakeContext();

	TArray<UE::AnimSequenceTrack::FLayerRootMotion, TInlineAllocator<ASTP_MAX_ANIM_SEQUENCE_LAYERS>> LayerMotions;
	const bool bPoseMirrored = !TrackPools.IsEmpty() && TrackPools[0].IsActiveIndex(TrackIndex) && TrackPools[0].GetData(TrackIndex).IsPoseMirrored();

	for (int32 LayerIndex = 0; LayerIndex < TrackPools.Num(); ++LayerIndex)
	{
		const float LayerWeight = Layers.IsValidIndex(LayerIndex) ? Layers[LayerIndex].Weight : 0.0f;
		const float RootWeight = State.LayerRootWeights.IsValidIndex(LayerIndex) ? State.LayerRootWeights[LayerIndex] : 0.0f;
		if (!TrackPools[LayerIndex].IsActiveIndex(TrackIndex) || LayerWeight <= 0.0f || RootWeight <= 0.0f)
		{
			continue;
		}

		FTrackLayerState TrackState;
		ResolveTrackLayerState(TrackIndex, LayerIndex, AnchorTime, TrackState);

		const FTransform Delta = UE::AnimSequenceTrack::EvaluateLayerRootMotion(Context, *TrackState.Target, TrackState.BlendState, TrackState.PreviousTarget, AnchorTime, EndTime);
		LayerMotions.Add({ Delta, LayerWeight * TrackState.Target->GetLayerWeight() * RootWeight });
	}

	const FTransform Result = UE::AnimSequenceTrack::ComposeRootMotion(LayerMotions);
	return bPoseMirrored ? UE::AnimSequenceTrack::MirrorRootMotion(Result, State.MirrorAxis) : Result;
}

void UAnimSequenceTransformProviderDataInstance::PrepareRootMotion()
{
	PrepareRootMotionAt(GetPreviousWorldTime(), GetWorldTime());
}

void UAnimSequenceTransformProviderDataInstance::PrepareRootMotionAt(double AnchorTime, double EndTime)
{
	if (!bEnableRootMotion || !RootMotionState)
	{
		return;
	}

	UE::TScopeLock Lock(SubmitChangesMutex);

	InitializeLoadedTracks(AnchorTime);

	FAnimSequenceRootMotionState& State = *RootMotionState;
	if (!State.PendingSlots.IsEmpty())
	{
		RetryPendingRootMotionSlots();
	}

	State.AnchorTime = AnchorTime;
	State.EndTime = EndTime;
}

FTransform UAnimSequenceTransformProviderDataInstance::GetRootMotion(int32 TrackIndex) const
{
	if (!bEnableRootMotion || !RootMotionState || TrackPools.IsEmpty() || !TrackPools[0].IsActiveIndex(TrackIndex))
	{
		return FTransform::Identity;
	}

	return EvaluateTrackRootMotion(TrackIndex, RootMotionState->AnchorTime, RootMotionState->EndTime);
}

void UAnimSequenceTransformProviderDataInstance::GetRootMotions(TArray<FAnimSequenceRootMotion>& OutRootMotions) const
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_AnimSequenceTransformProvider_GetRootMotions);
	CSV_SCOPED_TIMING_STAT(AnimSequenceTransformProvider, GetRootMotions);

	const int32 NumTracks = TrackPools.IsEmpty() ? 0 : TrackPools[0].GetNumTracks();
	OutRootMotions.SetNumUninitialized(NumTracks);

	constexpr int32 MinTracksPerTask = 64;
	ParallelFor(TEXT("ASTP.GetRootMotions"), NumTracks, MinTracksPerTask, [this, &OutRootMotions](int32 TrackIndex)
	{
		OutRootMotions[TrackIndex] = FAnimSequenceRootMotion::FromTransform(GetRootMotion(TrackIndex));
	});
}

FTransform UAnimSequenceTransformProviderDataInstance::GetSequenceRootMotion(int32 SequenceIndex, float StartPosition, float EndPosition) const
{
	if (!RootMotionState || !RootMotionState->Slots.IsValidIndex(SequenceIndex))
	{
		return FTransform::Identity;
	}

	const UE::AnimSequenceTrack::FRootMotionSlot& Slot = RootMotionState->Slots[SequenceIndex];
	if (!Slot.Track)
	{
		return FTransform::Identity;
	}

	const FTransform Delta = Slot.Track->ExtractRootMotionFromRange(StartPosition, EndPosition);
	return Slot.bMirrored ? UE::AnimSequenceTrack::MirrorRootMotion(Delta, RootMotionState->MirrorAxis) : Delta;
}
