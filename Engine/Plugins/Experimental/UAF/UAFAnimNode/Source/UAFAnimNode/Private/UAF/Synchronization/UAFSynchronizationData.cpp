// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Synchronization/UAFSynchronizationData.h"

#include "Animation/AnimSequence.h"

namespace UE::UAF
{
	
float FUAFPhaseTrack::FindPhaseForTime(float Time, FUAFPhaseTrackCache& Cache) const
{
	int32 Index = FindIndexForTime(Time, Cache.LastMarkerIndex);
	
	if (Index != INDEX_NONE)
	{
		const FUAFPhaseTrackPoint& Point1 = Points[Index];
		const FUAFPhaseTrackPoint& Point2 = Points[Index + 1];
		
		Cache.LastMarkerIndex = Index;
		float Phase = FMath::Lerp(Point1.Phase, Point2.Phase, (Time - Point1.Time) / (Point2.Time - Point1.Time));
		return Phase;
	}
	
	return 0.0f;
}
	
// modify next Time to be within the range of the animation's Sync Data
// Loop, for looping sequences, clamp for non-looping
float FUAFPhaseTrack::FitInTimeline(float Time) const
{	
	float FirstPointTime = Points[0].Time;
	float LastPointTime = Points.Last().Time;
		
	if (bLooping)
	{
		// looping animations should have a key auto-added at time 0, and animation end
		ensure(FMath::IsNearlyZero(FirstPointTime));
			
		if (Time > LastPointTime)
		{
			return Time - LastPointTime; 
		}
		else if (Time < 0)
		{
			return Time + LastPointTime;
		}
	}
	else
	{
		// for non-looping animations, just clamp to the end of valid times
		if (Time > LastPointTime)
		{
			return LastPointTime;
		}
		else if (Time < FirstPointTime)
		{
			return FirstPointTime;
		}
	}	
	return Time;
}
	
// This function gets the Phase value at the Current time, and the Phase value at the Current Time + DeltaTime
// And from that, computes a Phase Velocity in Phase/Second	
float FUAFPhaseTrack::GetPhaseVelocity(float CurrentTime, float DeltaTime, FUAFPhaseTrackCache& Cache) const
{
	// A frozen timeline (play rate or time dilation of 0) holds its phase. Dividing by its zero delta would give NaN, which stays in the phase.
	if (FMath::Abs(DeltaTime) <= UE_SMALL_NUMBER)
	{
		return 0.0f;
	}

	int32 Index = FindIndexForTime(CurrentTime, Cache.LastMarkerIndex);
	
	if (Index != INDEX_NONE)
	{
		const FUAFPhaseTrackPoint& Point1 = Points[Index];
		const FUAFPhaseTrackPoint& Point2 = Points[Index + 1];
			
		Cache.LastMarkerIndex = Index;
		
		float CurrentPhase = FMath::Lerp(Point1.Phase, Point2.Phase, (CurrentTime - Point1.Time) / (Point2.Time - Point1.Time));
		
		float NextTime = FitInTimeline(CurrentTime + DeltaTime);
		
		// Now that we've clamped or wrapped time, look up the second sample
		int32 NextIndex = FindIndexForTime(NextTime, Index);
		
		if (NextIndex != INDEX_NONE)
		{
			const FUAFPhaseTrackPoint& Point3 = Points[NextIndex];
			const FUAFPhaseTrackPoint& Point4 = Points[NextIndex + 1];
			float NextPhase = FMath::Lerp(Point3.Phase, Point4.Phase, (NextTime - Point3.Time) / (Point4.Time - Point3.Time));
			
			// unwrap phase
			if (DeltaTime > 0)
			{
				while (CurrentPhase > NextPhase)
				{
					// need better math for this 
					CurrentPhase --;
				}
			}
			else
			{
				while (CurrentPhase < NextPhase)
				{
					// need better math for this 
					CurrentPhase ++;
				}
			}
		
			return (NextPhase - CurrentPhase) / DeltaTime;
		}
	}
	
	return 1.0f;
}

float FUAFPhaseTrack::FindNextTimeForPhase(float &InOutPhase, bool bReverse, FUAFPhaseTrackCache& Cache) const
{
	float TargetPhase = InOutPhase;
	int32 Index = INDEX_NONE;
	
	if (bReverse)
	{
		Index = FindPrevIndexForPhase(InOutPhase, Cache.LastMarkerIndex, TargetPhase);
	}
	else
	{
		Index = FindNextIndexForPhase(InOutPhase, Cache.LastMarkerIndex, TargetPhase);
	}
	
	if (Index != INDEX_NONE)
	{
		const FUAFPhaseTrackPoint& Point1 = Points[Index];
		const FUAFPhaseTrackPoint& Point2 = Points[Index + 1];
		
		Cache.LastMarkerIndex = Index;
		float Weight = (TargetPhase - Point1.Phase) / (Point2.Phase - Point1.Phase);
		InOutPhase = FMath::Lerp(Point1.Phase, Point2.Phase, Weight);
		return FMath::Lerp(Point1.Time, Point2.Time, Weight);
	}
	
	return 0.0f;
}

// Search for the index of the Point just before Time, where the following Point is after Time
// Assumes that point will be found near StartIndex, and does a linear search either forwards or backwards from there
// We could have another version optimized for uncached lookups that does a binary search instead
int32 FUAFPhaseTrack::FindIndexForTime(float Time, uint32 StartIndex) const
{
	uint32 NumPoints = Points.Num();
	if (ensure(NumPoints > 1))
	{
		if (StartIndex >= NumPoints)
		{
			StartIndex = 0;
		}
		
		// todo: will want a reverse search here for negative playback rates for performance reasons (but this one should still work)
		for (uint32 i=0;i<NumPoints;i++)
		{
			uint32 Index = (StartIndex +i) % NumPoints;
			
			if (Index != NumPoints-1) // the time comparison should never pass for the last index, but explicitly exclude it anyway
			{
				uint32 NextIndex = (StartIndex+i+1) % NumPoints;
				if (Points[Index].Time <= Time  && Points[NextIndex].Time >= Time)
				{
					return Index;
				}
			}
		}	

	}
	
	return INDEX_NONE;
}

// Returns the Index where Phase is found between Points[Index] and Points[Index+1]
// SearchDirection: +1 to search forwards, -1 to search backwards
int32 FUAFPhaseTrack::FindIndexForAbsolutePhase(float Phase, uint32 StartIndex, int SearchDirection) const
{
	int32 SignedStartIndex = StartIndex;
	int32 NumPoints = Points.Num();
	if (SignedStartIndex >= NumPoints)
	{
		SignedStartIndex = 0;
	}
	
	if (ensure(NumPoints > 1))
	{
		for (int32 i=0;i<NumPoints;i++)
		{
			uint32 Index = FMath::WrapExclusive(SignedStartIndex + i*SearchDirection, 0, NumPoints);
			
			if (Index != NumPoints-1) // the phase comparison should never pass for the last index, but explicitly exclude it anyway
			{
				uint32 NextIndex = FMath::WrapExclusive(SignedStartIndex + i*SearchDirection + 1, 0, NumPoints);
				if (Points[Index].Phase <= Phase  && Points[NextIndex].Phase >= Phase)
				{
					return Index;
				}
			}
		}		
	}
	
	return INDEX_NONE;
}
	
// Forwards playback direction search
int32 FUAFPhaseTrack::FindNextIndexForPhase(float Phase, uint32 StartIndex, float& TargetPhase) const
{
	uint32 NumPoints = Points.Num();
	if (ensure(NumPoints > 1))
	{
		if (StartIndex >= NumPoints)
		{
			StartIndex = 0;
		}
		
		uint32 Index = StartIndex;
		
		float TargetFractionalPhase = FMath::Fractional(Phase);
		
		float CurrentPhase = Points[Index].Phase;
		float CurrentFractionalPhase = FMath::Fractional(CurrentPhase);
		float CurrentIntegerPhase = CurrentPhase - CurrentFractionalPhase;
		
		// take the fractional part of the target phase, and add it to the integer part of the starting sample's phase.
		TargetPhase = CurrentIntegerPhase + TargetFractionalPhase;
		if (TargetPhase < CurrentPhase)		{
			// Add one if it comes out below the current phase (if the fractional part of Phase was smaller than the fractional part of Phase)
			TargetPhase += 1.0f; // todo: positive playback direction assumption
		}
		
		// if the target phase we computed is larger than the maximum phase in our data, loop around to the start
		// todo: remove looping assumption (non-looping animations should return invalid phase when out of range)
		if (TargetPhase > Points.Last().Phase)
		{
			TargetPhase = TargetFractionalPhase;
			if (TargetPhase < Points[0].Phase)
			{
				TargetPhase += 1.0f;
			}
			// also wrap search start index
			Index = 0;
		}
			
		return FindIndexForAbsolutePhase(TargetPhase, Index, 1);
	}
	
	return INDEX_NONE;
}
	
// Reverse playback direction search
int32 FUAFPhaseTrack::FindPrevIndexForPhase(float Phase, uint32 StartIndex, float& TargetPhase) const
{
	uint32 NumPoints = Points.Num();
	if (ensure(NumPoints > 1))
	{
		if (StartIndex >= NumPoints-1)
		{
			StartIndex = 0;
		}
		
		uint32 Index = StartIndex;
		
		float TargetFractionalPhase = FMath::Fractional(Phase);
		
		float CurrentPhase = Points[Index+1].Phase;
		float CurrentFractionalPhase = FMath::Fractional(CurrentPhase);
		float CurrentIntegerPhase = CurrentPhase - CurrentFractionalPhase;
		
		// take the fractional part of the target phase, and add it to the integer part of the starting sample's phase.
		TargetPhase = CurrentIntegerPhase + TargetFractionalPhase;
		if (TargetPhase > CurrentPhase)
		{
			// Remove one if it comes out above the current phase (if the fractional part of Phase was larger than the fractional part of Phase)
			TargetPhase -= 1.0f;
		}
		
		// if the target phase we computed is smaller than the minimum phase in our data, then wrap it around to the absolute phase value on the other side
		// todo: remove looping assumption (non-looping animations should return invalid phase when out of range)
		if (TargetPhase < Points[0].Phase)
		{
			TargetPhase = FMath::Floor(Points.Last().Phase) + TargetFractionalPhase;
			if (TargetPhase > Points.Last().Phase)
			{
				TargetPhase -= 1.0f;
			}
			// also wrap search start index
			Index = Points.Num() - 2;
		}
			
		return FindIndexForAbsolutePhase(TargetPhase, Index, -1);
	}
	
	return INDEX_NONE;
}



#if WITH_EDITORONLY_DATA
	
		
float WrappedLerp(float InLeftPhase, float InRightPhase, float Alpha)
{
	// only call this function for wrapped interpolation
	ensure(InRightPhase < InLeftPhase);
	const float LeftPhase = InLeftPhase;
	// not sure the best math here...
	//    if the last marker is phase=2.5, and the first one is phase = 0, we want to make the right phase 3.0
	//    if last marker is phase = 2.0, and first marker is 0.5, we want to make it 2.5
	float RightPhase = InRightPhase + FMath::TruncToFloat(LeftPhase);
	if (RightPhase < LeftPhase)
	{
		RightPhase += 1;
	}
	
	return FMath::Lerp(LeftPhase, RightPhase, Alpha);
}

void UUAFSynchronizationData::BuildSyncData(UUAFSynchronizationSettings* Settings)
{
	
	UAnimSequence* Sequence = Cast<UAnimSequence>(GetOuter());

	if (!ensure(Sequence && Settings))
	{
		return;
	}

	TArray<FUAFPhaseTypeDescription*> PhaseTypes;

	// find which Phase Types exist in this sequence based on marker names
	for (FName& MarkerName : Sequence->UniqueMarkerNames)
	{
		for (FUAFPhaseTypeDescription& PhaseTypeDescription : Settings->PhaseTypeDescriptions)
		{
			if (PhaseTypeDescription.Markers.Contains(MarkerName))
			{
				PhaseTypes.AddUnique(&PhaseTypeDescription);
			}
		}
	}

	PhaseTracks.Reserve(PhaseTypes.Num());

	// Create sync data for each Phase Type found in this Sequence
	for (FUAFPhaseTypeDescription* PhaseType : PhaseTypes)
	{
		PhaseTracks.AddDefaulted();
		FUAFPhaseTrack& PhaseTrack = PhaseTracks.Last();
	
		PhaseTrack.PhaseId = PhaseType->PhaseId;
	
		bool bPrevPhaseValid = false;
		float PrevPhase = 0;
	
		for (FAnimSyncMarker& AuthoredMarker : Sequence->AuthoredSyncMarkers)
		{
			if (const FUAFCanonicalPhaseMarker* CanonicalMarker = PhaseType->Markers.FindByKey(AuthoredMarker.MarkerName))
			{
				float Phase = CanonicalMarker->Phase;
				if (bPrevPhaseValid)
				{
					while (Phase < PrevPhase)
					{
						// Phase is always increasing
						// if we've gone down to a sync marker with lower phase, then we've looped, add an integer that makes us greater than PrevPhase
						Phase += 1.0;
					}
				}
			
				PrevPhase = Phase;
				bPrevPhaseValid = true;
			
				PhaseTrack.Points.Add({ AuthoredMarker.Time, Phase, CanonicalMarker->MarkerName });
			}
		}
	
		if (Sequence->bLoop && PhaseTrack.Points.Num() >= 2)
		{
			PhaseTrack.bLooping = true;
		
			if (PhaseTrack.Points[0].Time > 0)
			{
				const FUAFPhaseTrackPoint& FirstPoint = PhaseTrack.Points[0];
				const FUAFPhaseTrackPoint& LastPoint = PhaseTrack.Points.Last();
			
				float Duration = Sequence->GetPlayLength();
				const float SegmentLength = Duration - LastPoint.Time + FirstPoint.Time;

				float EndPhase = WrappedLerp(LastPoint.Phase, FirstPoint.Phase, (Duration - LastPoint.Time) / SegmentLength);
			
				PhaseTrack.Points.Add({Duration, EndPhase, FName("End")});
				PhaseTrack.Points.Insert({0, FMath::Fractional(EndPhase), FName("Start")}, 0);
				
				if (PhaseTrack.Points[0].Phase > PhaseTrack.Points[1].Phase)
				{
					for (int i=1;i<PhaseTrack.Points.Num(); i++)
					{
						PhaseTrack.Points[i].Phase += 1.0f;						
					}
				}
			}
		}
	
		// for non-looping sequences, leave those areas with undefined phase for now.
		// options there are to extrapolate phase (continue at the same phase velocity as the first/last segment, or allow placing sync markers outside of the sequence time
	}
}
#endif
	
}