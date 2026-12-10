// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNodes/UAFMirrorNode.h"

#include "Animation/MirrorDataTable.h"
#include "Logging/StructuredLog.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescContainer.h"
#include "UAF/AnimNodes/IUAFAnimNodeBlendSpacePlayer.h"
#include "UAF/Notify/UAFNotifyInjectionUtils.h"

namespace UE::UAF
{
	///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
	// FUAFMirrorNodeDesc

	FUAFAnimNodePtr FUAFMirrorNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		if (bShouldMirror.HasBinding() == false && bShouldMirror.GetConstantValue() == false && Input.IsValid())
		{
			return Input.Get().CreateInstance(Context);
		}
		
		return MakeAnimNode<FUAFMirrorNode>(Context, *this);
	}

	///////////////////////////////////////////////////////////////////////////////////////////////////////////////////
	// FUAFMirrorNode

	FUAFMirrorNode::FUAFMirrorNode(FUAFAnimGraphUpdateContext& Context, const FUAFMirrorNodeDesc& InData, const FUAFAnimNodePtr& Child)
		: FUAFModifierAnimNode(Context)
		, Data(InData)
	{
		InitializeAs<FUAFMirrorNode>(Context);
		InitializeModifier(Context, InData, Child);

		if (Data.MirrorDataTable)
		{
			// Setup
			MirrorAnimOp.SetShouldMirror(Data.bShouldMirror.GetValue(Context.GetVariablesOwner()));
			MirrorAnimOp.SetMirrorDataTable(Data.MirrorDataTable);

			// Filtering / Channels
			MirrorAnimOp.SetShouldMirrorBones(Data.bShouldMirrorBones);
			MirrorAnimOp.SetShouldMirrorAttributes(Data.bShouldMirrorAttributes);
			MirrorAnimOp.SetShouldMirrorCurves(Data.bShouldMirrorCurves);

			MirrorAnimOp.SetDebugOwner(this);

			SetPostAnimOp(&MirrorAnimOp);
		}
	}
	
	void FUAFMirrorNode::PostMakeAnimNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode)
	{
		const FUAFNodeBundleScope* NodeBundle = Context.FindScoped<FUAFNodeBundleScope>();
		IUAFAnimNodeBlendSpacePlayer* BlendSpacePlayer = NodeBundle != nullptr ? Cast<IUAFAnimNodeBlendSpacePlayer>(NodeBundle->Find(IUAFAnimNodeBlendSpacePlayer::InterfaceId)) : nullptr;

		// Only the blend space this mirror is over. One that is deeper in a graph stays under this mirror, with the rest of the graph.
		FUAFMirrorNode* This = static_cast<FUAFMirrorNode*>(InOutNode.GetReference());
		const FUAFAnimNodePtr Below = This->GetChild();
		if (BlendSpacePlayer != nullptr && Below.IsValid()
			&& Below->FindInterface<IUAFAnimNodeBlendSpacePlayer>(EUAFAnimNodeSearchMode::StopAtNonModifier) == BlendSpacePlayer)
		{
			// The blend space gets a mirror over each of its samples, so that the notify injection site of a sample can come after its mirror.
			// Each is made over its sample, so the Input of the desc is not used.
			FUAFMirrorNodeDesc SampleMirrorDesc = This->Data;
			SampleMirrorDesc.Input.Reset();
			BlendSpacePlayer->AddSampleModifier(Context, [&SampleMirrorDesc](FUAFAnimGraphUpdateContext& SampleContext, const FUAFAnimNodePtr& Sample)
				{
					return MakeAnimNodeWithDesc<FUAFMirrorNode>(SampleContext, SampleMirrorDesc, Sample);
				});

			// This mirror is then not needed. It leaves, and the caller holds what was below it.
			This->ClearChild();
			InOutNode = Below;
			return;
		}

		// @TODO: Inside the site, this mirror is below a play rate that was made before it. Both map the target phase,
		// and the result depends on their order for reverse playback with a mirrored phase offset other than 0.5. Make them independent of order.
		Notify::MoveInsideNodeBundleInjectionSite(Context, InOutNode);
	}

	void* FUAFMirrorNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		// only return this for IUAFAnimNodeTimeline, if we are mirroring phase, and our child implements that interface
		if (Data.bShouldMirrorPhase && Id == IUAFAnimNodeTimeline::InterfaceId)
		{
			if (FUAFAnimNode* Child = GetChild())
			{
				if (Child->FindInterface<IUAFAnimNodeTimeline>())
				{
					return static_cast<IUAFAnimNodeTimeline*>(this);
				}
			}
		}
		
		return FUAFModifierAnimNode::GetInterface(Id, VisitorStack);
	}
	
	void FUAFMirrorNode::GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const
	{
		OutTimelineState = TimelineState;
	}

	FPhaseValue FUAFMirrorNode::ComputePhaseVelocity(float DeltaTime)
	{
		if (FUAFAnimNode* Child = GetChild())
		{
			if (IUAFAnimNodeTimeline* ChildTimeline = Child->FindInterface<IUAFAnimNodeTimeline>())
			{
				// just pass through to child
				return ChildTimeline->ComputePhaseVelocity(DeltaTime);
			}
		}
		
		return FPhaseValue();
	}	
	
	void FUAFMirrorNode::SetTimelineInitParams(const FUAFAnimNodeTimelineInitParams& InitParams)
	{
		if (FUAFAnimNode* Child = GetChild())
		{
			if (IUAFAnimNodeTimeline* ChildTimeline = Child->FindInterface<IUAFAnimNodeTimeline>())
			{
				if (MirrorAnimOp.GetShouldMirror() == false || InitParams.Type == EUAFAnimNodeTimelineInitType::Time)
				{
					ChildTimeline->SetTimelineInitParams(InitParams);
				}
				else
				{
					FUAFAnimNodeTimelineInitParams MirroredInitParams = { EUAFAnimNodeTimelineInitType::Phase, InitParams.Offset + Data.MirroredPhaseOffset };
					ChildTimeline->SetTimelineInitParams(MirroredInitParams);
				}
			}			
		}
	}
	
	
	void FUAFMirrorNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_Mirror_Update, FColor::Cyan);

		// Channel filters are non-bindable.
		MirrorAnimOp.SetShouldMirror(Data.bShouldMirror.GetValue(Context.GetVariablesOwner()));
		MirrorAnimOp.SetMirrorDataTable(Data.MirrorDataTable);

		// The results of the pose attribute requests made above this node pass through it, and are mirrored with the pose.
		MirrorAnimOp.SetPoseAttributeRequestsView(GetPoseAttributeRequestsView(*this));

		if (Data.bShouldMirrorPhase && MirrorAnimOp.GetShouldMirror())
		{
			float TargetPhase;
			if (Context.GetTargetPhase(TargetPhase))
			{
				RestoreTargetPhase = TargetPhase;
				Context.ClearTargetPhase();
				Context.SetTargetPhase(TargetPhase + Data.MirroredPhaseOffset);
				bSetTargetPhase = true;
			}
		}
	}

	void FUAFMirrorNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		if (bSetTargetPhase)
		{
			bSetTargetPhase = false;
			Context.ClearTargetPhase();
			Context.SetTargetPhase(RestoreTargetPhase);
		}
		
		if (FUAFAnimNode* Child = GetChild())
		{
			if (IUAFAnimNodeTimeline* ChildTimeline = Child->FindInterface<IUAFAnimNodeTimeline>())
			{
				ChildTimeline->GetTimelineState(TimelineState);
				
				if (Data.bShouldMirrorPhase && MirrorAnimOp.GetShouldMirror())
				{
					if (TimelineState.CurrentPhase.IsValid())
					{
						float OffsetPhase = TimelineState.CurrentPhase.GetValue() - Data.MirroredPhaseOffset;
						
						if (OffsetPhase < 0.0f)
						{
							OffsetPhase ++;
						}
						TimelineState.CurrentPhase.SetValue(OffsetPhase);
					}
				}
			}
				
		}
	}

	void FUAFMirrorNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		FUAFMirrorNode* That = static_cast<FUAFMirrorNode*>(This);
		Collector.AddPropertyReferencesWithStructARO(FUAFMirrorAnimOp::StaticStruct(), &That->MirrorAnimOp);
	}

#if UAF_TRACE_ENABLED
	FString FUAFMirrorNode::GetDebugName() const
	{
		static const FString Name = TEXT("Mirror Node");
		
		if (Data.MirrorDataTable)
		{
			return FString::Printf(TEXT("Mirror with %s"), *Data.MirrorDataTable->GetName());
		}
		else
		{
			return Name;
		}
	}

	UStruct* FUAFMirrorNode::GetDebugStruct() const
	{
		return FUAFMirrorNodeDesc::StaticStruct();
	}
#endif
	
} // namespace UE::UAF
