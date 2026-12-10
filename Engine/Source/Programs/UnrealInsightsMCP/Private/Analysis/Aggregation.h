// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"

// Frontend record/result types the MCP-typed overloads consume/produce. Only forward-declared here so an
// Export/ translation unit that includes this header for the pure core (AggregateDurations/ComputeMedian)
// does not transitively pull in the heavy TraceSession.h; Aggregation.cpp includes it for the definitions.
struct FScopeEvent;
struct FTimerAggregation;
struct FFrameStats;
struct FCounterSample;

/**
 * Shared aggregation math: median, per-timer duration aggregation, generic percentile, frame stats,
 * windowed aggregation, and LTTB downsampling.
 *
 * The genuinely-shared core is frontend-agnostic and operates on plain double lists:
 *   - ComputePercentile / ComputeMedian: the single median implementation (the server's linear-interp
 *     ComputePercentile(.,50) and the CLI's sort+avg-of-two-middles are numerically equivalent).
 *   - AggregateDurations: the one per-timer stat core. Both frontends feed it a prepared, already-unit-
 *     converted, already-clamped duration list; it returns count/total/min/max/avg/median. The two axes
 *     that legitimately differ between frontends are explicit parameters, NOT forks:
 *       * EAverageBasis  -- server averages per event (total / event count); CLI per frame (total /
 *         NumFrames).
 *       * EMinSeedPolicy -- the two frontends seed min/max differently, so empty / all-zero edge cases
 *         do not shift (see the enum).
 *     The unit basis (server ms vs CLI seconds) and the CSV "C.Avg == Count" quirk stay frontend-side.
 *
 * The MCP-typed overloads (AggregateTimer / AggregateTimerInWindow / ComputeFrameStats / LTTBDownsample)
 * adapt the server's FScopeEvent/FCounterSample records onto the pure core.
 */

namespace TraceAnalysisCore
{

// Divisor used to turn a duration total into a per-timer average.
enum class EAverageBasis
{
	PerEvent,	// server: total / (event count)
	PerFrame,	// CLI:    total / (frame count)
};

// How min/max are seeded before the reduction. Preserved per frontend so empty / all-zero inputs keep
// their existing results; the two agree on real (strictly positive) data.
enum class EMinSeedPolicy
{
	// Server: min seeded with TNumericLimits<double>::Max(), max with Lowest(), then FMath::Min/Max each
	// value.
	NumericLimits,
	// CLI: min/max seeded 0; while min is still <= 0 it takes the current value outright, otherwise
	// FMath::Min -- the "first strictly-positive value" trick.
	FirstPositive,
};

// Count/total/min/max/avg/median for one prepared duration list. Fields are in the caller's unit.
struct FDurationAggregate
{
	int32 Count = 0;
	double Total = 0.0;
	double Min = 0.0;
	double Max = 0.0;
	double Avg = 0.0;
	double Median = 0.0;
};

/**
 * Compute a percentile from a pre-sorted ascending array using linear interpolation between adjacent
 * ranks. Returns 0.0 if empty. Percentile is in [0, 100].
 */
double ComputePercentile(const TArray<double>& SortedValues, double Percentile);

/**
 * Median of an unsorted list (sorts a local copy; the caller's array is untouched). Returns 0.0 if empty.
 */
double ComputeMedian(TArray<double> Values);

/**
 * Reduce a prepared duration list to count/total/min/max/avg/median. Values must already be in the
 * caller's chosen unit and already clamped as that frontend requires. Returns an all-zero aggregate for an
 * empty list (matching the server's empty-timer defaults; the CLI never passes an empty list).
 *
 * @param Values     Prepared per-timer durations (server ms, CLI seconds).
 * @param Basis      Average divisor selector (PerEvent uses Count; PerFrame uses FrameCount).
 * @param FrameCount Frame count used only when Basis == PerFrame; ignored otherwise.
 * @param MinSeed    Per-frontend min/max seeding policy.
 */
FDurationAggregate AggregateDurations(const TArray<double>& Values, EAverageBasis Basis, int32 FrameCount,
	EMinSeedPolicy MinSeed);

/**
 * Self-time percentage for a timer: the share of its inclusive time spent in the timer body itself
 * (exclusive) rather than in its children, as ExclusiveTotal / InclusiveTotal * 100. Returns 0.0 when
 * InclusiveTotal <= 0. The two arguments must share a unit, but the result is both unit-independent (the
 * units cancel) and averaging-basis-independent (it reduces totals, not per-event / per-frame averages),
 * so the server (per-event, ms) and the CLI (per-frame, seconds) obtain the same value from their own
 * inclusive/exclusive totals.
 */
[[nodiscard]] double ComputeSelfTimePercent(double InclusiveTotal, double ExclusiveTotal);

/**
 * Aggregate all scope events for a single timer into summary statistics (count, total/avg/min/max/median
 * for inclusive and exclusive durations). Durations are converted from seconds to milliseconds and the
 * average is per event. Count == 0 (all-zero times) if Events is empty.
 */
FTimerAggregation AggregateTimer(uint32 TimerId, const FString& Name, const TArray<FScopeEvent>& Events);

/**
 * As AggregateTimer, restricted to events whose StartTime is in [WindowStart, WindowEnd). Events outside
 * the window are ignored.
 */
FTimerAggregation AggregateTimerInWindow(uint32 TimerId, const FString& Name,
	const TArray<FScopeEvent>& Events, double WindowStart, double WindowEnd);

/**
 * Compute frame statistics (count, min/max/avg, p50/p95/p99, hitch count, avg FPS) from consecutive frame
 * start times. Deltas are reported in milliseconds. Fewer than 2 start times yields a zeroed FFrameStats.
 *
 * @param StartTimes       Monotonic frame start times in seconds.
 * @param HitchThresholdMs Frame time above which a frame counts as a hitch.
 */
FFrameStats ComputeFrameStats(const TArray<double>& StartTimes, double HitchThresholdMs);

/**
 * LTTB (Largest Triangle Three Buckets) downsampling -- reduce N samples to TargetCount while preserving
 * the visual shape of the series. Input samples must be time-ordered. If TargetCount >= Samples.Num() or
 * TargetCount < 3, the full series is returned.
 *
 * @param Samples     Time-ordered samples to downsample.
 * @param TargetCount Desired output length.
 * @param OutTimes    Populated with selected sample times (ascending).
 * @param OutValues   Populated with corresponding sample values.
 */
void LTTBDownsample(const TArray<FCounterSample>& Samples, int32 TargetCount,
	TArray<double>& OutTimes, TArray<double>& OutValues);

} // namespace TraceAnalysisCore
