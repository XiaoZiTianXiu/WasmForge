// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFSequencePlayerNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeDescContainer.h"
#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"

#include "AnimationRuntime.h"
#include "Module/AnimNextModuleInstance.h"
#include "Graph/AnimNextAnimationGraph.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"
#include "UAF/Notify/UAFNotifyInjectionUtils.h"
#include "UAFLogging.h"
#include "UAF/Synchronization/UAFSynchronizationData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFSequencePlayerNode)

UAF_IMPLEMENT_ANIMNODE_CLONE(UE::UAF::FUAFSequencePlayerNode);

// Motion matching and the chooser build the wrapped form from code, and it is a node type of its own
UAF_IMPLEMENT_ANIMNODE_CLONE(UE::UAF::TUAFAnimNodeDescContainer<UE::UAF::FUAFSequencePlayerNode>);

namespace UE::UAF
{
	bool ShouldLoopSequence(const UAnimSequenceBase* Sequence, EAnimAssetLoopMode LoopMode)
	{
		switch (LoopMode)
		{
		case EAnimAssetLoopMode::Auto:
			return Sequence ? Sequence->bLoop : false;
		case EAnimAssetLoopMode::ForceLoop:
			return true;
		case EAnimAssetLoopMode::ForceNonLoop:
			return false;
		default:
			return false;
		}
	}
	
	FUAFSequencePlayerNode::FUAFSequencePlayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFSequencePlayerNodeDesc& InData)
		: FUAFAnimNode(Context)
	{
		InitializeAs<FUAFSequencePlayerNode>(Context);
	
		if (InData.Sequence)
		{
			const bool bIsLooping = ShouldLoopSequence(InData.Sequence, InData.LoopMode);

			constexpr bool bInterpolate = true;
			constexpr bool bExtractTrajectory = true;
			DecompressAnimOp.Initialize(InData.Sequence, InData.StartTime, bIsLooping, bInterpolate, bExtractTrajectory);
			DecompressAnimOp.SetDebugOwner(this);
			
			SyncData = InData.Sequence->FindMetaDataByClass<UUAFSynchronizationData>();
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

	FUAFSequencePlayerNode::FUAFSequencePlayerNode(FUAFAnimGraphUpdateContext& Context, const UAnimSequence* InSequence, EAnimAssetLoopMode InLoopMode)
		: FUAFAnimNode(Context)
	{
		InitializeAs<FUAFSequencePlayerNode>(Context);
	
		if (InSequence)
		{
			const bool bIsLooping = ShouldLoopSequence(InSequence, InLoopMode);

			constexpr bool bInterpolate = true;
			constexpr bool bExtractTrajectory = true;
			DecompressAnimOp.Initialize(InSequence, 0.0f, bIsLooping, bInterpolate, bExtractTrajectory);
			DecompressAnimOp.SetDebugOwner(this);
			
			SyncData = InSequence->FindMetaDataByClass<UUAFSynchronizationData>();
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

	void FUAFSequencePlayerNode::NetSerialize(FUAFNetArchive& NetAr)
	{
		FUAFAnimNode::NetSerialize(NetAr);

		FUAFMemoryArchive& Ar = NetAr;

		// SyncData is re-resolved from the sequence in PostNetSerialize, and SyncCache is rebuilt by
		// FindPhaseForTime, so neither is written
		Ar << CurrentPhase;
		Ar << PhaseVelocity;
		DecompressAnimOp.NetSerialize(Ar);
	}

	void FUAFSequencePlayerNode::PostNetSerialize(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFAnimNode::PostNetSerialize(Context);

		InitializeAs<FUAFSequencePlayerNode>(Context);

		if (const UAnimSequence* Sequence = DecompressAnimOp.GetAnimSequence())
		{
			DecompressAnimOp.SetDebugOwner(this);
			SetPostAnimOp(&DecompressAnimOp);

			SyncData = Sequence->FindMetaDataByClass<UUAFSynchronizationData>();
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

	void FUAFSequencePlayerNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_Update_SequenceController, FColor::Green);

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
				
				CurrentPhase = TargetPhase; // todo: this should be output from FindNextTimeForPhase, so it's actually in the phase range of the sequence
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

		// Trace the asset on the node as well, even though the DecompressAnimOp also traces it. This version, traced as a FUAFSequenceTraceInfo has a nice custom widget
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Asset", FConstStructView::Make(FUAFSequenceTraceInfo(DecompressAnimOp.GetAnimSequence(), DecompressAnimOp.GetCurrentTime())));
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "DeltaTime", DeltaTime);
		
		// Show In AssetInfo Tracks 
		UAF_TRACE_ASSETINFO(Context, GetDebugInstanceId(), DecompressAnimOp.GetAnimSequence(), Context.GetTotalWeight(), "Asset");
	}

	void FUAFSequencePlayerNode::PostMakeAnimNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode)
	{
		const FUAFSequencePlayerNode* This = static_cast<const FUAFSequencePlayerNode*>(InOutNode.GetReference());
		Notify::TryWrapWithImplicitInjectionSite(Context, InOutNode, This->DecompressAnimOp.GetAnimSequence());
	}

	void* FUAFSequencePlayerNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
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

	void FUAFSequencePlayerNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		FUAFSequencePlayerNode* That = static_cast<FUAFSequencePlayerNode*>(This);
		Collector.AddPropertyReferencesWithStructARO(FUAFDecompressAnimSequenceAnimOp::StaticStruct(), &That->DecompressAnimOp);
	}

#if UAF_TRACE_ENABLED
	FString FUAFSequencePlayerNode::GetDebugName() const
	{
		if (const UAnimSequence* Sequence = DecompressAnimOp.GetAnimSequence())
		{
			return Sequence->GetName();
		}
		else
		{
			return "Sequence Player";
		}
	}

	UStruct* FUAFSequencePlayerNode::GetDebugStruct() const
	{
		return FUAFSequencePlayerNodeDesc::StaticStruct();
	}
#endif
	
	void FUAFSequencePlayerNode::GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const
	{
		OutTimelineState.CurrentTime = DecompressAnimOp.GetCurrentTime();
		OutTimelineState.Duration = DecompressAnimOp.GetDuration();
		OutTimelineState.bIsLooping = DecompressAnimOp.IsLooping();
		OutTimelineState.bHasLooped = DecompressAnimOp.GetTimeAdvanceResult() == ETAA_Looped;
		OutTimelineState.bHasFinished = DecompressAnimOp.GetTimeAdvanceResult() == ETAA_Finished;
		
		OutTimelineState.CurrentPhase = CurrentPhase;
		OutTimelineState.PhaseVelocity = PhaseVelocity;
	}
	
	FPhaseValue FUAFSequencePlayerNode::ComputePhaseVelocity(float DeltaTime)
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

	void FUAFSequencePlayerNode::SetTimelineInitParams(const FUAFAnimNodeTimelineInitParams& InitParams)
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

	FTransform FUAFSequencePlayerNode::ExtractRootMotion(float StartTime, float DeltaTime, bool bAllowLooping) const
	{
		if (const UAnimSequence* AnimSequence = DecompressAnimOp.GetAnimSequence())
		{
			// We do not check for lifetimes, assume the sequence is alive during pose list execution.
			check(AnimSequence->IsValidLowLevel());

			const bool bIsLooping = DecompressAnimOp.IsLooping();

			// Make sure we don't extract outside our valid range
			StartTime = FMath::Clamp(StartTime, 0.0f, AnimSequence->GetPlayLength());

			return AnimSequence->ExtractRootMotion(FAnimExtractContext(static_cast<double>(StartTime), true, FDeltaTimeRecord(DeltaTime), bAllowLooping && bIsLooping));
		}

		return FTransform::Identity;
	}
	
	FUAFAnimNodePtr FUAFSequencePlayerNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFSequencePlayerNode>(Context, *this);
	}

	void* FUAFSequencePlayerNodeDesc::GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack)
	{
		if (Id == IUAFAnimNodeDescHasAsset::InterfaceId)
		{
			return static_cast<IUAFAnimNodeDescHasAsset*>(this);
		}

		return nullptr;
	}	
}
