// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindForceHistory.h"

namespace
{
	FDynamicWindForceHistorySample ResampleForceHistoryAtIndex(
		TConstArrayView<FDynamicWindForceSourceEvent> StateHistory,
		double SampleTime,
		int32 OlderEventIndex,
		double StrengthRampDuration)
	{
		const int32 NewerEventIndex = FMath::Min(OlderEventIndex + 1, StateHistory.Num() - 1);
		const FDynamicWindForceSourceEvent& OlderEvent = StateHistory[OlderEventIndex];
		const FDynamicWindForceSourceEvent& NewerEvent = StateHistory[NewerEventIndex];
		const float Alpha = OlderEventIndex == NewerEventIndex
			? 0.0f
			: float(FMath::Clamp((SampleTime - OlderEvent.Time) / FMath::Max(NewerEvent.Time - OlderEvent.Time, UE_DOUBLE_SMALL_NUMBER), 0.0, 1.0));

		FDynamicWindForceHistorySample Sample = {};
		Sample.Origin = FMath::Lerp(OlderEvent.Sample.Origin, NewerEvent.Sample.Origin, Alpha);
		const float StrengthAlpha = StrengthRampDuration > UE_DOUBLE_SMALL_NUMBER
			? float(FMath::Clamp((SampleTime - NewerEvent.Time) / StrengthRampDuration + 1.0, 0.0, 1.0))
			: (SampleTime < NewerEvent.Time ? 0.0f : 1.0f);
		Sample.Strength = FMath::Lerp(OlderEvent.Sample.Strength, NewerEvent.Sample.Strength, StrengthAlpha);
		Sample.LobeDirection = FMath::Lerp(OlderEvent.Sample.LobeDirection, NewerEvent.Sample.LobeDirection, Alpha).GetSafeNormal();
		Sample.Radius = FMath::Lerp(OlderEvent.Sample.Radius, NewerEvent.Sample.Radius, Alpha);
		Sample.HalfHeight = FMath::Lerp(OlderEvent.Sample.HalfHeight, NewerEvent.Sample.HalfHeight, Alpha);

		const float Falloff = FMath::Lerp(GetForceHistoryFalloffPower(OlderEvent.Sample), GetForceHistoryFalloffPower(NewerEvent.Sample), Alpha);
		const float Lobe = FMath::Lerp(GetForceHistoryLobeAmount(OlderEvent.Sample), GetForceHistoryLobeAmount(NewerEvent.Sample), Alpha);
		SetForceHistoryFalloffAndLobe(Sample, Falloff, Lobe);

		Sample.SampleTime = float(SampleTime);
		Sample.PropagationSpeed = FMath::Lerp(OlderEvent.Sample.PropagationSpeed, NewerEvent.Sample.PropagationSpeed, Alpha);
		SetForceHistoryCompression(Sample, FMath::Lerp(GetForceHistoryCompressionStrength(OlderEvent.Sample), GetForceHistoryCompressionStrength(NewerEvent.Sample), Alpha));
		return Sample;
	}
}

FDynamicWindForceHistorySample UE::DynamicWind::ResampleForceHistory(TConstArrayView<FDynamicWindForceSourceEvent> StateHistory, double SampleTime)
{
	check(!StateHistory.IsEmpty());

	int32 OlderEventIndex = 0;
	while (OlderEventIndex + 1 < StateHistory.Num() && StateHistory[OlderEventIndex + 1].Time < SampleTime)
	{
		++OlderEventIndex;
	}
	return ResampleForceHistoryAtIndex(StateHistory, SampleTime, OlderEventIndex, 0.0);
}

void UE::DynamicWind::ReconstructForceHistoryVelocities(TArrayView<FDynamicWindForceHistorySample> Samples, float SampleInterval)
{
	for (int32 SampleIndex = 0; SampleIndex < Samples.Num(); ++SampleIndex)
	{
		// Estimate velocity as the least-squares slope of position over a five-sample window.
		const int32 FirstIndex = FMath::Max(SampleIndex - 2, 0);
		const int32 LastIndex = FMath::Min(SampleIndex + 2, Samples.Num() - 1);
		const float MeanIndex = 0.5f * float(FirstIndex + LastIndex);
		const FVector ReferenceOrigin(Samples[SampleIndex].Origin);
		FVector PositionCovariance = FVector::ZeroVector;
		double TimeVariance = 0.0;
		for (int32 WindowIndex = FirstIndex; WindowIndex <= LastIndex; ++WindowIndex)
		{
			const double CenteredTime = (double(WindowIndex) - double(MeanIndex)) * double(SampleInterval);
			PositionCovariance += (FVector(Samples[WindowIndex].Origin) - ReferenceOrigin) * CenteredTime;
			TimeVariance += CenteredTime * CenteredTime;
		}
		Samples[SampleIndex].SourceVelocity = FVector3f(PositionCovariance / FMath::Max(TimeVariance, UE_DOUBLE_SMALL_NUMBER));
	}
}

FDynamicWindCullVolume UE::DynamicWind::BuildForceCullVolume(
	const FDynamicWindForce& Force,
	TConstArrayView<FDynamicWindForceHistorySample> History,
	TConstArrayView<FDynamicWindForceTemporalEventData> TemporalEventData)
{
	const uint32 ForceBasis = GetForceBasis(Force);
	const float LobeAmount = ForceBasis == DYNAMIC_WIND_FORCE_BASIS_RADIAL
		? FMath::Clamp(Force.LobeAmount, 0.0f, 1.0f)
		: 0.0f;
	float CullRadius = Force.Radius * FMath::Sqrt(1.0f + LobeAmount * LobeAmount);
	float ConeCosHalfAngle = -1.0f;
	FVector3f CullStart = Force.Origin + Force.LobeDirection * (Force.Radius * LobeAmount);
	FVector3f CullEnd = CullStart + Force.LobeDirection * Force.HalfHeight;

	if (ForceBasis == DYNAMIC_WIND_FORCE_BASIS_CONE)
	{
		const float HalfAngleRadians = FMath::Clamp(Force.LobeAmount, 0.0f, UE_HALF_PI);
		CullRadius = Force.Radius;
		CullStart = Force.Origin;
		CullEnd = Force.Origin + Force.LobeDirection * Force.Radius;
		ConeCosHalfAngle = FMath::Cos(HalfAngleRadians);
	}

	FDynamicWindCullVolume CullVolume;
	CullVolume.PairingStart = FVector4f::Zero();
	CullVolume.PairingEnd = FVector4f::Zero();
	CullVolume.PromotionStart = FVector4f::Zero();
	CullVolume.PromotionEnd = FVector4f::Zero();
	if (!FMath::IsNearlyZero(Force.Strength) || !TemporalEventData.IsEmpty())
	{
		CullVolume.PromotionStart = FVector4f(CullStart.X, CullStart.Y, CullStart.Z, CullRadius);
		CullVolume.PromotionEnd = FVector4f(CullEnd.X, CullEnd.Y, CullEnd.Z, ConeCosHalfAngle);
	}
	else
	{
		CullVolume.PromotionStart = FVector4f(0.0f, 0.0f, 0.0f, -1.0f);
		CullVolume.PromotionEnd = FVector4f(0.0f, 0.0f, 0.0f, -1.0f);
	}

	uint32 FirstActiveIndex = uint32(History.Num());
	uint32 LastActiveIndex = 0u;
	for (uint32 HistoryIndex = 0; HistoryIndex < uint32(History.Num()); ++HistoryIndex)
	{
		if (!FMath::IsNearlyZero(History[HistoryIndex].Strength))
		{
			FirstActiveIndex = FMath::Min(FirstActiveIndex, HistoryIndex);
			LastActiveIndex = HistoryIndex;
		}
	}

	if (FirstActiveIndex < uint32(History.Num()))
	{
		CullStart = History[FirstActiveIndex].Origin;
		CullEnd = History[LastActiveIndex].Origin;
		const FVector3f HistorySegment = CullEnd - CullStart;
		const float HistorySegmentLengthSquared = HistorySegment.SizeSquared();
		CullRadius = 0.0f;

		for (uint32 HistoryIndex = FirstActiveIndex; HistoryIndex <= LastActiveIndex; ++HistoryIndex)
		{
			const FDynamicWindForceHistorySample& Sample = History[HistoryIndex];
			if (FMath::IsNearlyZero(Sample.Strength))
			{
				continue;
			}

			const float SampleLobeAmount = GetForceHistoryLobeAmount(Sample);
			const float RadialLobe = ForceBasis == DYNAMIC_WIND_FORCE_BASIS_RADIAL
				? FMath::Clamp(SampleLobeAmount, 0.0f, 1.0f)
				: 0.0f;
			const float SampleExtent = Sample.Radius * (1.0f + RadialLobe) + Sample.HalfHeight;
			const float SegmentAlpha = HistorySegmentLengthSquared > UE_KINDA_SMALL_NUMBER
				? FMath::Clamp(FVector3f::DotProduct(Sample.Origin - CullStart, HistorySegment) / HistorySegmentLengthSquared, 0.0f, 1.0f)
				: 0.0f;
			const FVector3f ClosestPoint = CullStart + HistorySegment * SegmentAlpha;
			CullRadius = FMath::Max(CullRadius, FVector3f::Distance(Sample.Origin, ClosestPoint) + SampleExtent);
		}
		ConeCosHalfAngle = -1.0f;
	}

	if (FirstActiveIndex >= uint32(History.Num()) && !TemporalEventData.IsEmpty())
	{
		CullStart = TemporalEventData[0].Origin;
		CullEnd = TemporalEventData.Last().Origin;
		CullRadius = 0.0f;
	}

	const FVector3f PairingSegment = CullEnd - CullStart;
	const float PairingSegmentLengthSquared = PairingSegment.SizeSquared();
	for (const FDynamicWindForceTemporalEventData& Event : TemporalEventData)
	{
		const float SegmentAlpha = PairingSegmentLengthSquared > UE_KINDA_SMALL_NUMBER
			? FMath::Clamp(FVector3f::DotProduct(Event.Origin - CullStart, PairingSegment) / PairingSegmentLengthSquared, 0.0f, 1.0f)
			: 0.0f;
		const FVector3f ClosestPoint = CullStart + PairingSegment * SegmentAlpha;
		const float EventExtent = Force.Radius * (1.0f + LobeAmount) + Force.HalfHeight;
		CullRadius = FMath::Max(CullRadius, FVector3f::Distance(Event.Origin, ClosestPoint) + EventExtent);
		ConeCosHalfAngle = -1.0f;
	}

	if (CullVolume.PromotionStart.W >= 0.0f)
	{
		const FVector3f PromotionStart(CullVolume.PromotionStart);
		const FVector3f PromotionEnd(CullVolume.PromotionEnd);
		const float PromotionStartRadius = ForceBasis == DYNAMIC_WIND_FORCE_BASIS_CONE
			? 0.0f
			: CullVolume.PromotionStart.W;
		const float PromotionEndRadius = ForceBasis == DYNAMIC_WIND_FORCE_BASIS_CONE
			? Force.Radius * FMath::Tan(FMath::Clamp(Force.LobeAmount, 0.0f, UE_HALF_PI - UE_KINDA_SMALL_NUMBER))
			: CullVolume.PromotionStart.W;
		const float StartAlpha = PairingSegmentLengthSquared > UE_KINDA_SMALL_NUMBER
			? FMath::Clamp(FVector3f::DotProduct(PromotionStart - CullStart, PairingSegment) / PairingSegmentLengthSquared, 0.0f, 1.0f)
			: 0.0f;
		const float EndAlpha = PairingSegmentLengthSquared > UE_KINDA_SMALL_NUMBER
			? FMath::Clamp(FVector3f::DotProduct(PromotionEnd - CullStart, PairingSegment) / PairingSegmentLengthSquared, 0.0f, 1.0f)
			: 0.0f;
		CullRadius = FMath::Max(CullRadius, FVector3f::Distance(PromotionStart, CullStart + PairingSegment * StartAlpha) + PromotionStartRadius);
		CullRadius = FMath::Max(CullRadius, FVector3f::Distance(PromotionEnd, CullStart + PairingSegment * EndAlpha) + PromotionEndRadius);
	}

	CullVolume.PairingStart = FVector4f(CullStart.X, CullStart.Y, CullStart.Z, CullRadius);
	CullVolume.PairingEnd = FVector4f(CullEnd.X, CullEnd.Y, CullEnd.Z, ConeCosHalfAngle);
	return CullVolume;
}


namespace
{
	double GetHistoryDuration(const FDynamicWindForceSourceDesc& Source)
	{
		const float LobeAmount = GetForceBasis(Source.Force) == DYNAMIC_WIND_FORCE_BASIS_RADIAL
			? FMath::Clamp(Source.Force.LobeAmount, 0.0f, 1.0f)
			: 0.0f;
		const float PropagationExtent = Source.Force.Radius * (1.0f + LobeAmount) + Source.Force.HalfHeight;
		return double(FMath::Max(PropagationExtent, 1.0f))
			/ double(FMath::Max(Source.PropagationSpeed, 1.0f));
	}

	FDynamicWindForceHistorySample MakeSample(const FDynamicWindForceSourceDesc& Source, double TimeSeconds)
	{
		FDynamicWindForceHistorySample Sample = {};
		Sample.Origin = Source.Force.Origin;
		Sample.Strength = Source.Force.Strength;
		Sample.LobeDirection = Source.Force.LobeDirection;
		Sample.Radius = Source.Force.Radius;
		Sample.HalfHeight = Source.Force.HalfHeight;
		Sample.SampleTime = float(TimeSeconds);
		Sample.PropagationSpeed = UE::DynamicWind::ClampPropagationSpeed(Source.PropagationSpeed);
		Sample.SourceVelocity = FVector3f::ZeroVector;
		SetForceHistoryFalloffAndLobe(Sample, GetForceFalloffPower(Source.Force), Source.Force.LobeAmount);
		SetForceHistoryCompression(Sample, FMath::Max(Source.PropagationCompression, 0.0f));
		return Sample;
	}
}

void FDynamicWindForceSourceHistory::Synchronize(const FDynamicWindForceSourceDesc& Source, double TimeSeconds)
{
	Desc = Source;
	Desc.PropagationSpeed = UE::DynamicWind::ClampPropagationSpeed(Desc.PropagationSpeed);
	if (!UE::DynamicWind::CanEmitTemporalEvent(Source.HistorySampleCount))
	{
		StateHistory.Reset();
		TemporalEvents.Reset();
		return;
	}

	const FDynamicWindForceHistorySample CurrentSample = MakeSample(Desc, TimeSeconds);
	if (StateHistory.IsEmpty())
	{
		const double HistoryDuration = GetHistoryDuration(Desc);

		FDynamicWindForceSourceEvent& InitialEvent = StateHistory.AddDefaulted_GetRef();
		InitialEvent.Sample = CurrentSample;
		InitialEvent.Time = TimeSeconds - HistoryDuration;

		FDynamicWindForceSourceEvent& CurrentEvent = StateHistory.AddDefaulted_GetRef();
		CurrentEvent.Sample = CurrentSample;
		CurrentEvent.Time = TimeSeconds;

		LastMotionTime = TimeSeconds;
		bStopEventRecorded = true;
		return;
	}

	const FDynamicWindForceSourceEvent PreviousEvent = StateHistory.Last();
	FDynamicWindForceSourceEvent CurrentEvent;
	CurrentEvent.Sample = CurrentSample;
	CurrentEvent.Time = TimeSeconds;
	if (PreviousEvent == CurrentEvent)
	{
		return;
	}

	const double HistoryStartTime = TimeSeconds - GetHistoryDuration(Desc);
	if (PreviousEvent.Time < HistoryStartTime)
	{
		FDynamicWindForceSourceEvent& BridgeEvent = StateHistory.Add_GetRef(PreviousEvent);
		BridgeEvent.Time = HistoryStartTime;
	}

	const bool bOriginChanged = !PreviousEvent.Sample.Origin.Equals(CurrentSample.Origin, UE_KINDA_SMALL_NUMBER);
	StateHistory.Add(CurrentEvent);
	while (StateHistory.Num() >= UE::DynamicWind::MaxForceSourceStateEvents)
	{
		StateHistory.RemoveAt(1, 1, EAllowShrinking::No);
	}

	if (bOriginChanged)
	{
		LastMotionTime = TimeSeconds;
		bStopEventRecorded = false;
	}
}

bool FDynamicWindForceSourceHistory::EmitTemporalEvent(
	const FDynamicWindTemporalEventParameters& Parameters,
	double TimeSeconds)
{
	if (!UE::DynamicWind::CanEmitTemporalEvent(Desc.HistorySampleCount))
	{
		return false;
	}

	while (TemporalEvents.Num() >= UE::DynamicWind::MaxTemporalEventsPerSource)
	{
		TemporalEvents.RemoveAt(0, 1, EAllowShrinking::No);
	}

	FDynamicWindForceTemporalEvent& Event = TemporalEvents.AddDefaulted_GetRef();
	Event.Parameters = Parameters;
	Event.Strength = FMath::IsFinite(Desc.EventStrength) ? Desc.EventStrength : 0.0f;
	Event.Parameters.Duration = FMath::IsFinite(Event.Parameters.Duration) ? FMath::Max(Event.Parameters.Duration, UE_KINDA_SMALL_NUMBER) : UE_KINDA_SMALL_NUMBER;
	Event.Parameters.AttackTime = FMath::IsFinite(Event.Parameters.AttackTime) ? FMath::Max(Event.Parameters.AttackTime, 0.0f) : 0.0f;
	Event.Parameters.HoldTime = FMath::IsFinite(Event.Parameters.HoldTime) ? FMath::Max(Event.Parameters.HoldTime, 0.0f) : 0.0f;
	Event.Parameters.DecayTime = FMath::IsFinite(Event.Parameters.DecayTime) ? FMath::Max(Event.Parameters.DecayTime, 0.0f) : 0.0f;
	Event.Parameters.SuctionStrength = FMath::IsFinite(Event.Parameters.SuctionStrength) ? FMath::Max(Event.Parameters.SuctionStrength, 0.0f) : 0.0f;
	Event.Origin = Desc.Force.Origin;
	Event.PropagationSpeed = UE::DynamicWind::ClampPropagationSpeed(Desc.PropagationSpeed);
	Event.StartTime = TimeSeconds;
	return true;
}

bool FDynamicWindForceSourceHistory::Rebuild(
	double TimeSeconds,
	TArray<FDynamicWindForceHistorySample>& OutHistory,
	TArray<FDynamicWindForceTemporalEventData>& OutTemporalEventData,
	FDynamicWindForce& OutForce)
{
	const uint32 SampleCount = FMath::Clamp(Desc.HistorySampleCount, 0u, 255u);
	OutForce = Desc.Force;

	if (!UE::DynamicWind::CanEmitTemporalEvent(SampleCount))
	{
		SetForceHistoryRange(OutForce, 0u, 0u);
		StateHistory.Reset();
		return !FMath::IsNearlyZero(OutForce.Strength);
	}

	const double HistoryDuration = GetHistoryDuration(Desc);
	const double EventRetention = HistoryDuration * UE::DynamicWind::ForceHistoryRetentionScale;
	TemporalEvents.RemoveAll(
		[TimeSeconds, HistoryDuration](const FDynamicWindForceTemporalEvent& Event)
		{
			return UE::DynamicWind::CanDiscardTemporalEvent(Event, TimeSeconds, HistoryDuration);
		});

	const uint32 TemporalEventOffset = uint32(OutTemporalEventData.Num());
	for (const FDynamicWindForceTemporalEvent& Event : TemporalEvents)
	{
		FDynamicWindForceTemporalEventData& Record = OutTemporalEventData.AddDefaulted_GetRef();
		Record.Origin = Event.Origin;
		Record.StartTime = float(Event.StartTime);
		Record.Strength = Event.Strength;
		Record.PropagationSpeed = Event.PropagationSpeed;
		Record.Duration = Event.Parameters.Duration;
		Record.SuctionStrength = Event.Parameters.SuctionStrength;
		Record.AttackTime = Event.Parameters.AttackTime;
		Record.HoldTime = Event.Parameters.HoldTime;
		Record.DecayTime = Event.Parameters.DecayTime;
		Record.Type = uint32(Event.Parameters.Type);
		check(Record.Type <= DYNAMIC_WIND_TEMPORAL_EVENT_BURST);
	}

	OutForce.TemporalEventOffset = TemporalEventOffset;
	OutForce.TemporalEventCount = uint32(OutTemporalEventData.Num()) - TemporalEventOffset;

	if (!bStopEventRecorded && TimeSeconds - LastMotionTime >= UE::DynamicWind::SourceMotionStopInterval)
	{
		FDynamicWindForceSourceEvent& StopEvent = StateHistory.AddDefaulted_GetRef();
		StopEvent.Sample = MakeSample(Desc, TimeSeconds);
		StopEvent.Sample.SourceVelocity = FVector3f::ZeroVector;
		StopEvent.Time = TimeSeconds;
		bStopEventRecorded = true;
	}

	while (StateHistory.Num() >= UE::DynamicWind::MaxForceSourceStateEvents)
	{
		StateHistory.RemoveAt(1, 1, EAllowShrinking::No);
	}

	if (StateHistory.IsEmpty())
	{
		return false;
	}

	// Retain one predecessor before the window so interpolation still brackets its oldest tap.
	while (StateHistory.Num() > 1 && StateHistory[1].Time < TimeSeconds - EventRetention)
	{
		StateHistory.RemoveAt(0, 1, EAllowShrinking::No);
	}

	const uint32 HistoryOffset = uint32(OutHistory.Num());
	const double StrengthRampDuration = HistoryDuration / double(SampleCount - 1u);
	int32 OlderEventIndex = 0;
	double PreviousSampleTime = -DBL_MAX;
	for (uint32 SampleIndex = 0; SampleIndex < SampleCount; ++SampleIndex)
	{
		const double SampleTime = TimeSeconds - HistoryDuration
			+ HistoryDuration * double(SampleIndex) / double(SampleCount - 1u);
		check(SampleTime >= PreviousSampleTime);
		while (OlderEventIndex + 1 < StateHistory.Num() && StateHistory[OlderEventIndex + 1].Time < SampleTime)
		{
			++OlderEventIndex;
		}
		OutHistory.Add(ResampleForceHistoryAtIndex(StateHistory, SampleTime, OlderEventIndex, StrengthRampDuration));
		PreviousSampleTime = SampleTime;
	}

	const float SampleInterval = float(HistoryDuration / double(SampleCount - 1u));
	const TArrayView<FDynamicWindForceHistorySample> SourceHistory = MakeArrayView(OutHistory).Slice(HistoryOffset, SampleCount);
	UE::DynamicWind::ReconstructForceHistoryVelocities(SourceHistory, SampleInterval);

	SetForceHistoryRange(OutForce, HistoryOffset, SampleCount);
	OutForce.Strength = SourceHistory.Last().Strength;
	return OutForce.TemporalEventCount > 0u
		|| !FMath::IsNearlyZero(OutForce.Strength)
		|| SourceHistory.ContainsByPredicate(
			[](const FDynamicWindForceHistorySample& Sample)
			{
				return !FMath::IsNearlyZero(Sample.Strength);
			});
}
