// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DynamicWindParameters.h"
#include "Shared/DynamicWindCommon.h"

struct FDynamicWindForceSourceDesc
{
	uint64 SourceId = 0;
	FDynamicWindForce Force = {};
	uint32 HistorySampleCount = 0;
	float EventStrength = 0.0f;
	float PropagationSpeed = 1.0f;
	float PropagationCompression = 0.0f;
};

struct FDynamicWindForceTemporalEvent
{
	FDynamicWindTemporalEventParameters Parameters;
	FVector3f Origin = FVector3f::ZeroVector;
	float Strength = 0.0f;
	float PropagationSpeed = 1.0f;
	double StartTime = 0.0;
};

struct FDynamicWindForceSourceEvent
{
	FDynamicWindForceHistorySample Sample = {};
	double Time = 0.0;

	/** Compares source-authored state; timestamp and reconstructed velocity are derived metadata. */
	bool operator==(const FDynamicWindForceSourceEvent& Other) const
	{
		return Sample.Origin.Equals(Other.Sample.Origin, UE_KINDA_SMALL_NUMBER)
			&& FMath::IsNearlyEqual(Sample.Strength, Other.Sample.Strength)
			&& Sample.LobeDirection.Equals(Other.Sample.LobeDirection, UE_KINDA_SMALL_NUMBER)
			&& FMath::IsNearlyEqual(Sample.Radius, Other.Sample.Radius)
			&& FMath::IsNearlyEqual(Sample.HalfHeight, Other.Sample.HalfHeight)
			&& Sample.PackedFalloffAndLobe == Other.Sample.PackedFalloffAndLobe
			&& Sample.PackedCompression == Other.Sample.PackedCompression
			&& FMath::IsNearlyEqual(Sample.PropagationSpeed, Other.Sample.PropagationSpeed);
	}

	bool operator!=(const FDynamicWindForceSourceEvent& Other) const
	{
		return !(*this == Other);
	}
};

struct FDynamicWindForceSourceHistory
{
	FDynamicWindForceSourceDesc Desc;
	TArray<FDynamicWindForceSourceEvent> StateHistory;
	TArray<FDynamicWindForceTemporalEvent> TemporalEvents;
	double LastMotionTime = 0.0;
	bool bStopEventRecorded = true;

	void Synchronize(const FDynamicWindForceSourceDesc& Source, double TimeSeconds);
	bool EmitTemporalEvent(const FDynamicWindTemporalEventParameters& Parameters, double TimeSeconds);

	bool Rebuild(
		double TimeSeconds,
		TArray<FDynamicWindForceHistorySample>& OutHistory,
		TArray<FDynamicWindForceTemporalEventData>& OutTemporalEventData,
		FDynamicWindForce& OutForce);
};

namespace UE::DynamicWind
{
constexpr float MinimumTemporalEventHistoryIntervals = 4.0f;
constexpr double ForceHistoryRetentionScale = 1.25;
constexpr double SourceMotionStopInterval = 1.0 / 30.0;
constexpr int32 MaxTemporalEventsPerSource = 32;
constexpr int32 MaxForceSourceStateEvents = 512;

inline bool CanEmitTemporalEvent(uint32 HistorySampleCount)
{
	return HistorySampleCount >= 2u;
}

inline float GetTemporalEventDuration(const FDynamicWindTemporalEventParameters& Parameters)
{
	const float Duration = Parameters.Type == EDynamicWindTemporalEventType::Burst
		? FMath::Max(Parameters.AttackTime, 0.0f)
			+ FMath::Max(Parameters.HoldTime, 0.0f)
			+ FMath::Max(Parameters.DecayTime, 0.0f)
		: FMath::Max(Parameters.Duration, 0.0f);

	return FMath::Max(Duration, UE_KINDA_SMALL_NUMBER);
}

inline float EvaluateTemporalEvent(const FDynamicWindForceTemporalEvent& Event, double TimeSeconds)
{
	const float Age = float(TimeSeconds - Event.StartTime);
	const float Duration = GetTemporalEventDuration(Event.Parameters);
	if (Age < 0.0f || Age > Duration)
	{
		return 0.0f;
	}

	if (Event.Parameters.Type == EDynamicWindTemporalEventType::Friedlander)
	{
		const float Position = FMath::Clamp(Age / Duration, 0.0f, 1.0f);
		const float Tail = 1.0f - Position;
		const float Weight = (1.0f - 4.0f * Position) * Tail * Tail * Tail;
		return Event.Strength * Weight
			* (Weight < 0.0f ? FMath::Max(Event.Parameters.SuctionStrength, 0.0f) : 1.0f);
	}

	if (Event.Parameters.Type == EDynamicWindTemporalEventType::Pulse)
	{
		return Event.Strength * FMath::Sin(UE_PI * Age / Duration);
	}

	const float AttackEnd = FMath::Max(Event.Parameters.AttackTime, 0.0f);
	const float HoldEnd = AttackEnd + FMath::Max(Event.Parameters.HoldTime, 0.0f);
	if (Age < AttackEnd)
	{
		return Event.Strength * Age / FMath::Max(AttackEnd, UE_KINDA_SMALL_NUMBER);
	}

	if (Age <= HoldEnd)
	{
		return Event.Strength;
	}

	const float DecayTime = FMath::Max(Event.Parameters.DecayTime, 0.0f);
	return Event.Strength * FMath::Clamp(
		1.0f - (Age - HoldEnd) / FMath::Max(DecayTime, UE_KINDA_SMALL_NUMBER),
		0.0f,
		1.0f);
}

inline float EvaluateTemporalEvents(TConstArrayView<FDynamicWindForceTemporalEvent> Events, double TimeSeconds)
{
	float Strength = 0.0f;
	for (const FDynamicWindForceTemporalEvent& Event : Events)
	{
		Strength += EvaluateTemporalEvent(Event, TimeSeconds);
	}
	return Strength;
}

inline bool CanDiscardTemporalEvent(const FDynamicWindForceTemporalEvent& Event, double TimeSeconds, double HistoryDuration)
{
	return Event.StartTime + GetTemporalEventDuration(Event.Parameters)
		< TimeSeconds - HistoryDuration;
}

FDynamicWindForceHistorySample ResampleForceHistory(TConstArrayView<FDynamicWindForceSourceEvent> StateHistory, double SampleTime);

void ReconstructForceHistoryVelocities(TArrayView<FDynamicWindForceHistorySample> Samples, float SampleInterval);

FDynamicWindCullVolume BuildForceCullVolume(
	const FDynamicWindForce& Force,
	TConstArrayView<FDynamicWindForceHistorySample> History,
	TConstArrayView<FDynamicWindForceTemporalEventData> TemporalEventData);

inline bool HasHistorySampleArrived(
	const FDynamicWindForceHistorySample& Sample,
	const FVector3f& WorldPosition,
	float TimeSeconds)
{
	const float ArrivalTime = Sample.SampleTime
		+ FVector3f::Distance(WorldPosition, Sample.Origin)
		/ FMath::Max(Sample.PropagationSpeed, 1.0f);
	return ArrivalTime <= TimeSeconds;
}
}
