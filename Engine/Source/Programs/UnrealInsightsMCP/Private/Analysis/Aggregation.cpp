// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Aggregation.h"

#include "TraceSession.h"

namespace TraceAnalysisCore
{

double ComputePercentile(const TArray<double>& SortedValues, double Percentile)
{
	if (SortedValues.Num() == 0)
	{
		return 0.0;
	}
	if (SortedValues.Num() == 1)
	{
		return SortedValues[0];
	}

	double Rank = (Percentile / 100.0) * (SortedValues.Num() - 1);
	int32 LowerIdx = FMath::FloorToInt32(Rank);
	int32 UpperIdx = FMath::CeilToInt32(Rank);

	if (LowerIdx == UpperIdx)
	{
		return SortedValues[LowerIdx];
	}

	double Fraction = Rank - LowerIdx;
	return SortedValues[LowerIdx] + Fraction * (SortedValues[UpperIdx] - SortedValues[LowerIdx]);
}

double ComputeMedian(TArray<double> Values)
{
	if (Values.Num() == 0)
	{
		return 0.0;
	}

	Values.Sort();
	return ComputePercentile(Values, 50.0);
}

FDurationAggregate AggregateDurations(const TArray<double>& Values, EAverageBasis Basis, int32 FrameCount,
	EMinSeedPolicy MinSeed)
{
	FDurationAggregate Agg;
	Agg.Count = Values.Num();
	if (Values.Num() == 0)
	{
		return Agg;
	}

	double Total = 0.0;
	double Min;
	double Max;

	if (MinSeed == EMinSeedPolicy::NumericLimits)
	{
		Min = TNumericLimits<double>::Max();
		Max = TNumericLimits<double>::Lowest();
		for (double Value : Values)
		{
			Total += Value;
			Min = FMath::Min(Min, Value);
			Max = FMath::Max(Max, Value);
		}
	}
	else // FirstPositive -- CLI seeding quirk; kept verbatim (do not "clean up")
	{
		Min = 0.0;
		Max = 0.0;
		for (double Value : Values)
		{
			Min = Min > 0.0 ? FMath::Min(Min, Value) : Value;
			Max = FMath::Max(Max, Value);
			Total += Value;
		}
	}

	Agg.Total = Total;
	Agg.Min = Min;
	Agg.Max = Max;

	const int32 Divisor = (Basis == EAverageBasis::PerEvent) ? Agg.Count : FrameCount;
	Agg.Avg = (Divisor > 0) ? (Total / static_cast<double>(Divisor)) : 0.0;

	// One shared median (sorts a local copy; Values is untouched so the per-frontend accumulation order
	// above is unaffected).
	Agg.Median = ComputeMedian(Values);

	return Agg;
}

double ComputeSelfTimePercent(double InclusiveTotal, double ExclusiveTotal)
{
	// Guard the zero/negative inclusive case (empty timer, or clamped-to-zero durations) rather than
	// dividing; a timer with no measured inclusive time has no meaningful self-time share.
	return (InclusiveTotal > 0.0) ? (ExclusiveTotal / InclusiveTotal) * 100.0 : 0.0;
}

FTimerAggregation AggregateTimer(uint32 TimerId, const FString& Name, const TArray<FScopeEvent>& Events)
{
	FTimerAggregation Agg;
	Agg.Name = Name;
	Agg.TimerId = TimerId;
	Agg.Count = Events.Num();

	if (Events.Num() == 0)
	{
		return Agg;
	}

	// Collect inclusive/exclusive durations (seconds -> ms), guarding non-finite / negative values from
	// scope-stack edge cases, then reduce through the shared per-event core.
	TArray<double> InclusiveTimes;
	TArray<double> ExclusiveTimes;
	InclusiveTimes.Reserve(Events.Num());
	ExclusiveTimes.Reserve(Events.Num());

	for (const FScopeEvent& Event : Events)
	{
		double Inc = Event.Duration * 1000.0;
		double Exc = Event.ExclusiveDuration * 1000.0;

		if (!FMath::IsFinite(Inc) || Inc < 0.0)
		{
			Inc = 0.0;
		}
		if (!FMath::IsFinite(Exc) || Exc < 0.0)
		{
			Exc = 0.0;
		}

		InclusiveTimes.Add(Inc);
		ExclusiveTimes.Add(Exc);
	}

	const FDurationAggregate IncAgg =
		AggregateDurations(InclusiveTimes, EAverageBasis::PerEvent, 0, EMinSeedPolicy::NumericLimits);
	const FDurationAggregate ExcAgg =
		AggregateDurations(ExclusiveTimes, EAverageBasis::PerEvent, 0, EMinSeedPolicy::NumericLimits);

	Agg.TotalInclusiveTime = IncAgg.Total;
	Agg.MinInclusiveTime = IncAgg.Min;
	Agg.MaxInclusiveTime = IncAgg.Max;
	Agg.AvgInclusiveTime = IncAgg.Avg;
	Agg.MedianInclusiveTime = IncAgg.Median;

	Agg.TotalExclusiveTime = ExcAgg.Total;
	Agg.MinExclusiveTime = ExcAgg.Min;
	Agg.MaxExclusiveTime = ExcAgg.Max;
	Agg.AvgExclusiveTime = ExcAgg.Avg;
	Agg.MedianExclusiveTime = ExcAgg.Median;

	return Agg;
}

FTimerAggregation AggregateTimerInWindow(uint32 TimerId, const FString& Name,
	const TArray<FScopeEvent>& Events, double WindowStart, double WindowEnd)
{
	TArray<FScopeEvent> Filtered;
	Filtered.Reserve(Events.Num() / 4);

	for (const FScopeEvent& Event : Events)
	{
		if (Event.StartTime >= WindowStart && Event.StartTime < WindowEnd)
		{
			Filtered.Add(Event);
		}
	}

	return AggregateTimer(TimerId, Name, Filtered);
}

FFrameStats ComputeFrameStats(const TArray<double>& StartTimes, double HitchThresholdMs)
{
	FFrameStats Stats;

	if (StartTimes.Num() < 2)
	{
		return Stats;
	}

	TArray<double> FrameTimesMs;
	FrameTimesMs.Reserve(StartTimes.Num() - 1);

	double TotalMs = 0.0;
	double MinMs = TNumericLimits<double>::Max();
	double MaxMs = TNumericLimits<double>::Lowest();
	int32 HitchCount = 0;

	for (int32 i = 1; i < StartTimes.Num(); ++i)
	{
		double DeltaMs = (StartTimes[i] - StartTimes[i - 1]) * 1000.0;
		FrameTimesMs.Add(DeltaMs);

		TotalMs += DeltaMs;
		MinMs = FMath::Min(MinMs, DeltaMs);
		MaxMs = FMath::Max(MaxMs, DeltaMs);

		if (DeltaMs > HitchThresholdMs)
		{
			++HitchCount;
		}
	}

	Stats.Count = FrameTimesMs.Num();
	Stats.MinMs = MinMs;
	Stats.MaxMs = MaxMs;
	Stats.AvgMs = TotalMs / FrameTimesMs.Num();
	Stats.HitchCount = HitchCount;

	FrameTimesMs.Sort();
	Stats.P50Ms = ComputePercentile(FrameTimesMs, 50.0);
	Stats.P95Ms = ComputePercentile(FrameTimesMs, 95.0);
	Stats.P99Ms = ComputePercentile(FrameTimesMs, 99.0);

	Stats.AvgFps = (Stats.AvgMs > 0.0) ? (1000.0 / Stats.AvgMs) : 0.0;

	return Stats;
}

void LTTBDownsample(const TArray<FCounterSample>& Samples, int32 TargetCount,
	TArray<double>& OutTimes, TArray<double>& OutValues)
{
	int32 N = Samples.Num();
	if (N <= TargetCount || TargetCount < 3)
	{
		OutTimes.Reserve(N);
		OutValues.Reserve(N);
		for (const FCounterSample& S : Samples)
		{
			OutTimes.Add(S.Time);
			OutValues.Add(S.Value);
		}
		return;
	}

	OutTimes.Reserve(TargetCount);
	OutValues.Reserve(TargetCount);

	OutTimes.Add(Samples[0].Time);
	OutValues.Add(Samples[0].Value);

	double BucketSize = static_cast<double>(N - 2) / (TargetCount - 2);

	int32 PreviousSelectedIndex = 0;

	// The TargetCount-2 candidate buckets span Samples[1 .. N-2]; Samples[0] and Samples[N-1] are
	// emitted unconditionally either side of this loop.
	for (int32 Bucket = 0; Bucket < TargetCount - 2; ++Bucket)
	{
		int32 BucketStart = static_cast<int32>(Bucket * BucketSize) + 1;
		int32 BucketEnd = static_cast<int32>((Bucket + 1) * BucketSize) + 1;
		BucketEnd = FMath::Min(BucketEnd, N - 1);

		int32 NextBucketStart = BucketEnd;
		int32 NextBucketEnd = static_cast<int32>((Bucket + 2) * BucketSize) + 1;
		NextBucketEnd = FMath::Min(NextBucketEnd, N);

		double AvgNextTime = 0.0;
		double AvgNextValue = 0.0;
		int32 NextCount = NextBucketEnd - NextBucketStart;
		if (NextCount > 0)
		{
			for (int32 i = NextBucketStart; i < NextBucketEnd; ++i)
			{
				AvgNextTime += Samples[i].Time;
				AvgNextValue += Samples[i].Value;
			}
			AvgNextTime /= NextCount;
			AvgNextValue /= NextCount;
		}

		// Find point in current bucket that forms largest triangle
		double MaxArea = -1.0;
		int32 BestIndex = BucketStart;

		double PrevTime = Samples[PreviousSelectedIndex].Time;
		double PrevValue = Samples[PreviousSelectedIndex].Value;

		for (int32 i = BucketStart; i < BucketEnd; ++i)
		{
			double Area = FMath::Abs(
				(PrevTime - AvgNextTime) * (Samples[i].Value - PrevValue) -
				(PrevTime - Samples[i].Time) * (AvgNextValue - PrevValue));
			if (Area > MaxArea)
			{
				MaxArea = Area;
				BestIndex = i;
			}
		}

		OutTimes.Add(Samples[BestIndex].Time);
		OutValues.Add(Samples[BestIndex].Value);
		PreviousSelectedIndex = BestIndex;
	}

	OutTimes.Add(Samples.Last().Time);
	OutValues.Add(Samples.Last().Value);
}

} // namespace TraceAnalysisCore
