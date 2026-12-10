// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFScalePlayRateNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFScalePlayRateNode)

namespace UE::UAF
{
	FUAFScalePlayRateNode::FUAFScalePlayRateNode(FUAFAnimGraphUpdateContext& Context, const FUAFScalePlayRateNodeDesc& Data, const FUAFAnimNodePtr& Child)
		: FUAFModifierAnimNode(Context)
		, PlayRateMultiplier(Data.PlayRateMultiplier)
	{
		InitializeAs<FUAFScalePlayRateNode>(Context);
		InitializeModifier(Context, Data, Child);
		
		// have to sample the multiplier here because SetTimelineInitParams doesn't have a context
		Multiplier = PlayRateMultiplier.GetValue(Context.GetVariablesOwner());
	}

	void FUAFScalePlayRateNode::SetPlayRate(float PlayRate)
	{
		PlayRateMultiplier.ClearBinding();
		PlayRateMultiplier.SetConstantValue(PlayRate);
	}

	void FUAFScalePlayRateNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		Multiplier = PlayRateMultiplier.GetValue(Context.GetVariablesOwner());
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "PlayRateMultiplier", Multiplier);
		Context.PushPlayRate(Multiplier);
		
		if (Multiplier < 0)
		{
			float TargetPhase;
			if (Context.GetTargetPhase(TargetPhase))
			{
				RestoreTargetPhase = TargetPhase;
				// for negative playback rates we have to invert the target phase
				// for now, dropping whole part of target phase because it's difficult to invert
				TargetPhase = 1.0f - FMath::Fractional(TargetPhase);
				Context.ClearTargetPhase();
				Context.SetTargetPhase(TargetPhase);
				bSetTargetPhase = true;
			}
		}
	}

	void FUAFScalePlayRateNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		Context.PopPlayRate();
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
				
				if (FMath::IsNearlyZero(Multiplier))
				{
					TimelineState.PhaseVelocity = 0;
				}
				else if (Multiplier >0)
				{
					TimelineState.Duration /= Multiplier;
					TimelineState.CurrentTime /= Multiplier;
					if (TimelineState.PhaseVelocity.IsValid())
					{
						TimelineState.PhaseVelocity.SetValue(TimelineState.PhaseVelocity.GetValue() * Multiplier);
					}
				}
				else if (Multiplier < 0)
				{
					TimelineState.Duration /= -Multiplier;
					TimelineState.CurrentTime = TimelineState.Duration + (TimelineState.CurrentTime / Multiplier);
					if (TimelineState.PhaseVelocity.IsValid())
					{
						TimelineState.PhaseVelocity.SetValue(TimelineState.PhaseVelocity.GetValue() * -Multiplier);
					}
					
					if (TimelineState.CurrentPhase.IsValid())
					{
						// for now, dropping whole part of current phase because it's difficult to invert
						TimelineState.CurrentPhase = 1.0f - FMath::Fractional(TimelineState.CurrentPhase.GetValue());
					}
				}
			}
				
		}
	}

	void* FUAFScalePlayRateNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		if (Id == IUAFAnimNodeTimeline::InterfaceId)
		{
			if (FUAFAnimNode* Child = GetChild())
			{
				if (Child->FindInterface<IUAFAnimNodeTimeline>())
				{
					return static_cast<IUAFAnimNodeTimeline*>(this);
				}
			}
		}
		
		if (Id == IUAFAnimNodeScalePlayRate::InterfaceId)
		{
			return static_cast<IUAFAnimNodeScalePlayRate*>(this);
		}
		
		return FUAFModifierAnimNode::GetInterface(Id, VisitorStack);
	}

	void FUAFScalePlayRateNode::GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const
	{
		OutTimelineState = TimelineState;
	}

	FPhaseValue FUAFScalePlayRateNode::ComputePhaseVelocity(float DeltaTime)
	{
		if (FUAFAnimNode* Child = GetChild())
		{
			if (IUAFAnimNodeTimeline* ChildTimeline = Child->FindInterface<IUAFAnimNodeTimeline>())
			{
				// float PredictedMultiplier = PlayRateMultiplier.GetValue(Context.GetVariablesOwner());
				// todo: ComputePhaseVelocity needs to accept a context, so we can evaluate the play rate for the current frame.
				//       In the mean time use last frame's

				// we want to make sure any contained sequences predict their phase velocity based on a multiplied time step (to account for crossing sync marker boundaries)
				// then also scale that phase velocity based on the multiplier (but don't negate it for negative playback rates)
				TimelineState.PhaseVelocity = ChildTimeline->ComputePhaseVelocity(DeltaTime * Multiplier);
				if (TimelineState.PhaseVelocity.IsValid())
				{
					TimelineState.PhaseVelocity.SetValue(TimelineState.PhaseVelocity.GetValue() * fabs(Multiplier));
				}
				return TimelineState.PhaseVelocity;
			}
		}
		
		return FPhaseValue();
	}
	
	void FUAFScalePlayRateNode::SetTimelineInitParams(const FUAFAnimNodeTimelineInitParams& InitParams)
	{
		if (FUAFAnimNode* Child = GetChild())
		{
			if (IUAFAnimNodeTimeline* ChildTimeline = Child->FindInterface<IUAFAnimNodeTimeline>())
			{
				if (InitParams.Type == EUAFAnimNodeTimelineInitType::Time)
				{
					// if the start offset is passed in as absolute time, scale it by the play rate
					// todo: SetTimelineInitParams needs to accept a context so we can read the multiplier here... for now read in constructor
					FUAFAnimNodeTimelineInitParams ScaledInitParams = {EUAFAnimNodeTimelineInitType::Time, InitParams.Offset * Multiplier};
					ChildTimeline->SetTimelineInitParams(ScaledInitParams);
				}
				else
				{
					if (Multiplier < 0)
					{
						// for negative playback rate, we need to invert phase
						float FractionalPhase = FMath::Fractional(InitParams.Offset);
						float TargetPhase = 1.0f - FractionalPhase;
						// todo: dropping whole part of phase offset, because I'm not sure how to translate that.
						
						FUAFAnimNodeTimelineInitParams ScaledInitParams = {EUAFAnimNodeTimelineInitType::Phase, TargetPhase};
						ChildTimeline->SetTimelineInitParams(ScaledInitParams);
					}
					else
					{
						ChildTimeline->SetTimelineInitParams(InitParams);
					}
				}
			}			
		}
	}


#if UAF_TRACE_ENABLED

	FString FUAFScalePlayRateNode::GetDebugName() const
	{
		static FString Name("Scale Play Rate");
		return Name;
	}

	UStruct* FUAFScalePlayRateNode::GetDebugStruct() const
	{
		return FUAFScalePlayRateNodeDesc::StaticStruct();
	}
#endif

	FUAFAnimNodePtr FUAFScalePlayRateNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFScalePlayRateNode>(Context, *this);
	}
}
