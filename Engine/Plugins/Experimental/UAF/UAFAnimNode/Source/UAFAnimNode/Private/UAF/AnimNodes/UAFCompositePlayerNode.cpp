// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFCompositePlayerNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeDescContainer.h"
#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"
#include "UAF/AnimNodeCore/UAFAssetTraceInfo.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"

#include "AnimationRuntime.h"
#include "Module/AnimNextModuleInstance.h"
#include "Graph/AnimNextAnimationGraph.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"
#include "UAF/Notify/UAFNotifyInjectionUtils.h"
#include "UAFLogging.h"
#include "UAF/Synchronization/UAFSynchronizationData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFCompositePlayerNode)

UAF_IMPLEMENT_ANIMNODE_CLONE(UE::UAF::FUAFCompositePlayerNode);

// Register the descriptor-container form for cloning and serialization as well.
UAF_IMPLEMENT_ANIMNODE_CLONE(UE::UAF::TUAFAnimNodeDescContainer<UE::UAF::FUAFCompositePlayerNode>);

namespace UE::UAF
{
	FUAFCompositePlayerNode::FUAFCompositePlayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFCompositePlayerNodeDesc& InData)
		: FUAFAnimNode(Context)
	{
		InitializeAs<FUAFCompositePlayerNode>(Context);

		if (InData.Composite)
		{
			const bool bIsLooping = ShouldLoopSequence(InData.Composite, InData.LoopMode);

			constexpr bool bInterpolate = true;
			constexpr bool bExtractTrajectory = true;
			DecompressAnimOp.Initialize(InData.Composite, InData.StartTime, bIsLooping, bInterpolate, bExtractTrajectory);
			DecompressAnimOp.SetDebugOwner(this);

			SyncData = InData.Composite->FindMetaDataByClass<UUAFSynchronizationData>();
			if (SyncData)
			{
				if (SyncData->PhaseTracks.Num() == 0)
				{
					SyncData = nullptr;
				}
			}

			SetPostAnimOp(&DecompressAnimOp);
		}
		else
		{
			SetPostAnimOp(FUAFNullAnimOp::Get());
		}
	}

	FUAFCompositePlayerNode::FUAFCompositePlayerNode(FUAFAnimGraphUpdateContext& Context, const UAnimComposite* InComposite, EAnimAssetLoopMode InLoopMode)
		: FUAFAnimNode(Context)
	{
		InitializeAs<FUAFCompositePlayerNode>(Context);

		if (InComposite)
		{
			const bool bIsLooping = ShouldLoopSequence(InComposite, InLoopMode);

			constexpr bool bInterpolate = true;
			constexpr bool bExtractTrajectory = true;
			DecompressAnimOp.Initialize(InComposite, 0.0f, bIsLooping, bInterpolate, bExtractTrajectory);
			DecompressAnimOp.SetDebugOwner(this);

			SyncData = InComposite->FindMetaDataByClass<UUAFSynchronizationData>();
			if (SyncData)
			{
				if (SyncData->PhaseTracks.Num() == 0)
				{
					SyncData = nullptr;
				}
			}

			SetPostAnimOp(&DecompressAnimOp);
		}
		else
		{
			SetPostAnimOp(FUAFNullAnimOp::Get());
		}
	}

	void FUAFCompositePlayerNode::NetSerialize(FUAFNetArchive& NetAr)
	{
		FUAFAnimNode::NetSerialize(NetAr);

		FUAFMemoryArchive& Ar = NetAr;

		// SyncData is re-resolved from the composite in PostNetSerialize, and SyncCache is rebuilt by
		// FindPhaseForTime, so neither is written
		Ar << CurrentPhase;
		Ar << PhaseVelocity;
		DecompressAnimOp.NetSerialize(Ar);
	}

	void FUAFCompositePlayerNode::PostNetSerialize(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFAnimNode::PostNetSerialize(Context);

		InitializeAs<FUAFCompositePlayerNode>(Context);
		SyncData = nullptr;
		SyncCache = FUAFPhaseTrackCache();

		if (const UAnimComposite* Composite = DecompressAnimOp.GetAnimComposite())
		{
			DecompressAnimOp.SetDebugOwner(this);
			SetPostAnimOp(&DecompressAnimOp);

			SyncData = Composite->FindMetaDataByClass<UUAFSynchronizationData>();
			if (SyncData != nullptr && SyncData->PhaseTracks.Num() == 0)
			{
				SyncData = nullptr;
			}
		}
		else
		{
			SetPostAnimOp(FUAFNullAnimOp::Get());
		}
	}

	void FUAFCompositePlayerNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_Update_CompositeController, FColor::Green);

		float DeltaTime = Context.GetDeltaTime();
		float TargetPhase;
		if (Context.GetTargetPhase(TargetPhase))
		{
			if (SyncData)
			{
				const FUAFPhaseTrack& SyncTrack = SyncData->PhaseTracks[0]; // todo: select phase track based on something from the context

				float Time = SyncTrack.FindNextTimeForPhase(TargetPhase, DeltaTime < 0,SyncCache);

				if (DeltaTime > 0)
				{
					if (Time < DecompressAnimOp.GetCurrentTime())
					{
						// assume we looped (todo: output loop state from FindNextTimeForPhase, and handle negative playback rate)
						Time = Time + DecompressAnimOp.GetDuration();
					}
				}
				else
				{
					if (Time > DecompressAnimOp.GetCurrentTime())
					{
						// assume we looped (todo: output loop state from FindNextTimeForPhase, and handle negative playback rate)
						Time = Time - DecompressAnimOp.GetDuration();
					}
				}

				DeltaTime = Time - DecompressAnimOp.GetCurrentTime();

				DecompressAnimOp.AdvanceTime(DeltaTime);

				CurrentPhase = TargetPhase; // todo: this should be output from FindNextTimeForPhase, so it's actually in the phase range of the composite
			}
			else
			{
				// Sync to target Phase for animations with no sync markers
				TargetPhase = FMath::Fractional(TargetPhase);
				float TickToPhase = TargetPhase;

				if (CurrentPhase.IsValid())
				{
					if (TickToPhase - CurrentPhase.GetValue() < 0)
					{
						// todo: support negative playback rates correctly
						TickToPhase += 1.0f;
					}
				}

				DeltaTime = (TickToPhase * DecompressAnimOp.GetDuration()) - DecompressAnimOp.GetCurrentTime();

				DecompressAnimOp.AdvanceTime(DeltaTime);

				CurrentPhase = TargetPhase;
			}

		}
		else
		{
			DecompressAnimOp.AdvanceTime(DeltaTime);

			if (SyncData)
			{
				const FUAFPhaseTrack& SyncTrack = SyncData->PhaseTracks[0]; // todo: select phase track based on something from the context
				CurrentPhase = SyncTrack.FindPhaseForTime(DecompressAnimOp.GetCurrentTime(), SyncCache);
			}
			else
			{
				// Phase computation for animations with no sync markers
				CurrentPhase =  (DecompressAnimOp.GetDuration() < UE_SMALL_NUMBER) ? 0 : DecompressAnimOp.GetCurrentTime() / DecompressAnimOp.GetDuration();
			}
		}

		DecompressAnimOp.SetCapturedNotifyState(Context.GetTotalWeight(), Context.IsBlendingOut());
		DecompressAnimOp.SetPoseAttributeRequestsView(GetPoseAttributeRequestsView(*this));

		// Trace the composite rather than the segment sequence that plays. FUAFSequenceTraceInfo holds a UAnimSequence
		// and its timeline widget reads sequence sync markers, so the composite uses the generic asset row.
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Asset", FConstStructView::Make(FUAFAssetTraceInfo(DecompressAnimOp.GetAnimComposite())));
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "DeltaTime", DeltaTime);

		// Show In AssetInfo Tracks
		UAF_TRACE_ASSETINFO(Context, GetDebugInstanceId(), DecompressAnimOp.GetAnimComposite(), Context.GetTotalWeight(), "Asset");
	}

	void FUAFCompositePlayerNode::PostMakeAnimNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode)
	{
		const FUAFCompositePlayerNode* This = static_cast<const FUAFCompositePlayerNode*>(InOutNode.GetReference());
		Notify::TryWrapWithImplicitInjectionSite(Context, InOutNode, This->DecompressAnimOp.GetAnimComposite());
	}

	void* FUAFCompositePlayerNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		if (Id == IUAFAnimNodeTimeline::InterfaceId)
		{
			return static_cast<IUAFAnimNodeTimeline*>(this);
		}

		if (Id == IUAFRootMotionProvider::InterfaceId)
		{
			return static_cast<IUAFRootMotionProvider*>(this);
		}

		return nullptr;
	}

	void FUAFCompositePlayerNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		FUAFCompositePlayerNode* That = static_cast<FUAFCompositePlayerNode*>(This);
		Collector.AddPropertyReferencesWithStructARO(FUAFDecompressAnimCompositeAnimOp::StaticStruct(), &That->DecompressAnimOp);
	}

#if UAF_TRACE_ENABLED
	FString FUAFCompositePlayerNode::GetDebugName() const
	{
		if (const UAnimComposite* Composite = DecompressAnimOp.GetAnimComposite())
		{
			return Composite->GetName();
		}
		else
		{
			return "Composite Player";
		}
	}

	UStruct* FUAFCompositePlayerNode::GetDebugStruct() const
	{
		return FUAFCompositePlayerNodeDesc::StaticStruct();
	}
#endif

	void FUAFCompositePlayerNode::GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const
	{
		OutTimelineState.CurrentTime = DecompressAnimOp.GetCurrentTime();
		OutTimelineState.Duration = DecompressAnimOp.GetDuration();
		OutTimelineState.bIsLooping = DecompressAnimOp.IsLooping();
		OutTimelineState.bHasLooped = DecompressAnimOp.GetTimeAdvanceResult() == ETAA_Looped;
		OutTimelineState.bHasFinished = DecompressAnimOp.GetTimeAdvanceResult() == ETAA_Finished;

		OutTimelineState.CurrentPhase = CurrentPhase;
		OutTimelineState.PhaseVelocity = PhaseVelocity;
	}

	FPhaseValue FUAFCompositePlayerNode::ComputePhaseVelocity(float DeltaTime)
	{
		if (SyncData)
		{
			const FUAFPhaseTrack& SyncTrack = SyncData->PhaseTracks[0]; // todo: select phase track based on something from the context
			PhaseVelocity = SyncTrack.GetPhaseVelocity(DecompressAnimOp.GetCurrentTime(), DeltaTime, SyncCache);
		}
		else
		{
			// PhaseVelocity Computation for animations without sync markers
			PhaseVelocity =  (DecompressAnimOp.GetDuration() < UE_SMALL_NUMBER) ? 0 : 1.0f / DecompressAnimOp.GetDuration();
		}

		return PhaseVelocity;
	}

	void FUAFCompositePlayerNode::SetTimelineInitParams(const FUAFAnimNodeTimelineInitParams& InitParams)
	{
		if (InitParams.Type == EUAFAnimNodeTimelineInitType::Time)
		{
			DecompressAnimOp.SetCurrentTime(InitParams.Offset);

			if (SyncData)
			{
				const FUAFPhaseTrack& SyncTrack = SyncData->PhaseTracks[0]; // todo: select phase track based on something from the context
				CurrentPhase = SyncTrack.FindPhaseForTime(DecompressAnimOp.GetCurrentTime(), SyncCache);
			}
			else
			{
				// Phase computation for animations with no sync markers
				CurrentPhase =  (DecompressAnimOp.GetDuration() < UE_SMALL_NUMBER) ? 0 : DecompressAnimOp.GetCurrentTime() / DecompressAnimOp.GetDuration();
			}
		}
		else if (InitParams.Type == EUAFAnimNodeTimelineInitType::Phase)
		{
			if (SyncData)
			{
				const FUAFPhaseTrack& SyncTrack = SyncData->PhaseTracks[0]; // todo: select phase track based on something from the context
				float StartPhase = InitParams.Offset;
				float StartTime = SyncTrack.FindNextTimeForPhase(StartPhase, false, SyncCache);
				CurrentPhase = StartPhase;
				DecompressAnimOp.SetCurrentTime(StartTime);
			}
			else
			{
				// Phase Initialization for animations with no sync markers
				DecompressAnimOp.SetCurrentTime(InitParams.Offset * DecompressAnimOp.GetDuration());
				CurrentPhase = InitParams.Offset;
			}
		}
	}

	FTransform FUAFCompositePlayerNode::ExtractRootMotion(float StartTime, float DeltaTime, bool bAllowLooping) const
	{
		return DecompressAnimOp.ExtractRootMotion(StartTime, DeltaTime, bAllowLooping);
	}

	FUAFAnimNodePtr FUAFCompositePlayerNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFCompositePlayerNode>(Context, *this);
	}

	void* FUAFCompositePlayerNodeDesc::GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack)
	{
		if (Id == IUAFAnimNodeDescHasAsset::InterfaceId)
		{
			return static_cast<IUAFAnimNodeDescHasAsset*>(this);
		}

		return nullptr;
	}
}
