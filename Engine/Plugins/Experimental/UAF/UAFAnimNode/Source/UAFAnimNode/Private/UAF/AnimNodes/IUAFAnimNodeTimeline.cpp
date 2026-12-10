// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "StructUtils/StructView.h"


namespace UE::UAF
{
	void TraceTimelineState(FUAFAnimGraphUpdateContext& Context, FUAFAnimNode* Node)
	{
#if UAF_TRACE_ENABLED
		if (UE_TRACE_CHANNELEXPR_IS_ENABLED(UAFChannel))
		{
			if (const IUAFAnimNodeTimeline* Timeline = Cast<IUAFAnimNodeTimeline>(Node))
			{
				FUAFAnimNodeTimelineState TimelineState;
				FUAFTimelineDebugState DebugState;
				Timeline->GetTimelineState(TimelineState);
				
				DebugState.CurrentTime = TimelineState.CurrentTime;
				DebugState.Duration = TimelineState.Duration;
				if (TimelineState.CurrentPhase.IsValid())
				{
					DebugState.CurrentPhase = TimelineState.CurrentPhase.GetValue();
				}
				if (TimelineState.PhaseVelocity.IsValid())
				{
					DebugState.PhaseVelocity = TimelineState.PhaseVelocity.GetValue();
				}
				
				DebugState.bIsLooping = TimelineState.bIsLooping;
				DebugState.bHasLooped = TimelineState.bHasLooped;
				DebugState.bHasFinished = TimelineState.bHasFinished;
				
				// Trace timeline data as a struct so it will show in an expandable section separately from other node properties
				UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), Node->GetDebugInstanceId(), "TimelineState", FStructView::Make(DebugState));
			}
		}
#endif
	}
	
	FPhaseValue FPhaseValue::Lerp(FPhaseValue PhaseValueA, FPhaseValue PhaseValueB, float AlphaValue)
	{
		if (PhaseValueA.IsValid() && PhaseValueB.IsValid())
		{
			return FPhaseValue(FMath::Lerp(PhaseValueA.GetValue(), PhaseValueB.GetValue(), AlphaValue));				
		}
		else if (PhaseValueA.IsValid())
		{
			return PhaseValueA;
		}
		else
		{
			return PhaseValueB;
		}
	}
	
	bool FUAFAnimNodeTimelineState::AdvancePhase(float DeltaTime)
	{
		if (CurrentPhase.IsValid() && PhaseVelocity.IsValid())
		{
			CurrentPhase.SetValue(CurrentPhase.GetValue() + PhaseVelocity.GetValue() * DeltaTime);
			if (CurrentPhase.GetValue() < 0)
			{
				// for negative Phase Velocities, wrap around to 1.0 if Phase goes below 0
				CurrentPhase.SetValue( CurrentPhase.GetValue() + 1);
			}
			return true;
		}
		return false;
	}
	
	void FUAFAnimNodeTimelineState::Combine(const FUAFAnimNodeTimelineState& TimelineStateA, const FUAFAnimNodeTimelineState& TimelineStateB, float AlphaValue,
												FUAFAnimNodeTimelineState& OutTimelineState)
	{
		OutTimelineState.bIsLooping = TimelineStateA.bIsLooping || TimelineStateB.bIsLooping;
		OutTimelineState.bHasLooped = TimelineStateA.bHasLooped || TimelineStateB.bHasLooped;
		OutTimelineState.bHasFinished = TimelineStateA.bHasFinished || TimelineStateB.bHasFinished;
		
		// Linear blend of Phase Velocity
		OutTimelineState.PhaseVelocity = FPhaseValue::Lerp(TimelineStateA.PhaseVelocity, TimelineStateB.PhaseVelocity, AlphaValue);
		
		// This should also be blended, however it needs to do a more complex blend involving only the fractional part
		// so for now assuming children are in phase sync in which case it doesn't matter which one we copy
		OutTimelineState.CurrentPhase = TimelineStateA.CurrentPhase;
		
		// to match with how linear interpolation of phase velocity affects playback duration, blended Duration inverse blended.
		if (TimelineStateA.Duration > UE_SMALL_NUMBER && TimelineStateB.Duration > UE_SMALL_NUMBER)
		{
			OutTimelineState.Duration = 1.0/FMath::Lerp(1.0/TimelineStateA.Duration, 1.0/TimelineStateB.Duration, AlphaValue);
			
			// then we blend current time linearly based on duration... this value is useful really only for "branch when X seconds are left in the animation" type use cases
			// current time will not blend very nicely in cases where there are multiple cycles out of sync and we are not in the same cycle in both anims
			// as a result we will pick either the A or B version (they will be the same except when Sync Marker based phase, and/or multiple loops get involved)
			if (AlphaValue < 0.5)
			{
				OutTimelineState.CurrentTime = TimelineStateA.CurrentTime * OutTimelineState.Duration / TimelineStateA.Duration;
			}
			else
			{
				OutTimelineState.CurrentTime = TimelineStateB.CurrentTime * OutTimelineState.Duration / TimelineStateB.Duration;
			}
		}
		else
		{
			// if either timeline had 0 duration fallback to a linear blend
			OutTimelineState.Duration = FMath::Lerp(TimelineStateA.Duration, TimelineStateB.Duration, AlphaValue);
			OutTimelineState.CurrentTime = FMath::Lerp(TimelineStateA.CurrentTime, TimelineStateB.CurrentTime, AlphaValue);
		}
	}
}
