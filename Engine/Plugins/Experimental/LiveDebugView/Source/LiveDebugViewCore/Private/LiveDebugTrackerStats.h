// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "LiveDebugValue.h"
#include "LiveDebugViewSpec.h"

/** Tracker maths with no world or object state. */
namespace UE::LiveDebugView::TrackerStats
{

/** Numeric changes smaller than this aren't changes. */
constexpr double ChangeTolerance = 1e-4;

/** Within ChangeTolerance, both NaN, or the same infinity. */
bool IsSameNumber(double Previous, double Current);

/**
 * Whether Previous -> Current counts for a count metric, and by how much (OutAmount: the size of a numeric change,
 * otherwise 1). Bools count as numbers, so "rising" on a bool means turning true.
 */
bool IsTransition(ECountMode Mode, const FValue& Previous, const FValue& Current, double& OutAmount);

/**
 * An identity of a non-numeric value for "change" counts (display strings truncate arrays and round vectors),
 * prefixed by its type; null and destroyed objects are both "". Very long identities become a length and hash, and
 * reflected values their FPropertyRef::HashContent. Raw must not be detached, so structs can be read in full.
 */
FString ValueIdentity(const FValue& Raw);

struct FSampleStats
{
	double Min = 0.0;
	double Mean = 0.0;
	double Max = 0.0;
	double P95 = 0.0;
};

/** Min, mean, max and 95th percentile (nearest rank). Values is reordered. False when there are no values. */
bool ComputeSampleStats(TArrayView<double> Values, FSampleStats& OutStats);

/** How a stat combines across rows for the TOTAL row. */
enum class ECombine : uint8
{
	Sum,
	Mean,
	Min,
	Max
};

/** Counts, rates and amounts add up; _min and _ago take the smallest, _max and _p95 the largest; other sample stats average. */
ECombine GetCombine(FStringView StatSuffix, bool bCountMetric);

double Combine(ECombine Rule, TConstArrayView<double> Values);

/** Distinct recent error messages with counts. Messages unseen for KeepSeconds drop out; at most MaxMessages are kept. */
class FRecentErrors
{
public:
	static constexpr double KeepSeconds = 5.0;
	static constexpr int32 MaxMessages = 20;

	void Add(const FString& Message, double Time);
	void Prune(double Now);

	/** "message", or "message (xN)" when it occurred more than once, most recent first. */
	TArray<FString> ToStrings() const;

	bool IsEmpty() const
	{
		return Entries.IsEmpty();
	}

private:
	struct FEntry
	{
		int64 Count = 0;
		double LastTime = 0.0;
	};
	TMap<FString, FEntry> Entries;
};

} // namespace UE::LiveDebugView::TrackerStats
