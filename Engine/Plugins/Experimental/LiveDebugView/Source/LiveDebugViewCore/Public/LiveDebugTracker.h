// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "LiveDebugViewResult.h"
#include "LiveDebugViewSpec.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "UObject/ObjectKey.h"

class FJsonObject;
class UObject;
class UWorld;

namespace UE::LiveDebugView
{

namespace TrackerStats
{
class FRecentErrors;
}

/**
 * Samples a tracker spec's metrics per selected row and keeps rolling-window stats. Rows outlive the selection and their
 * object; past MaxRows, dead rows are dropped first, then those out of the selection longest.
 */
class FTracker
{
public:
	LIVEDEBUGVIEWCORE_API FTracker(FTrackerSpec InSpec, double InStartTime);
	LIVEDEBUGVIEWCORE_API ~FTracker();

	const FTrackerSpec& GetSpec() const
	{
		return Spec;
	}

	/** The latest table and errors, ready to draw. */
	const FViewResult& GetResult() const
	{
		return Result;
	}

	int32 GetRowCount() const
	{
		return Rows.Num();
	}

	/** Re-selects rows ~1/s, samples at the spec's rate and rebuilds the table at most ~10/s. */
	LIVEDEBUGVIEWCORE_API void Tick(UWorld& World, UObject* Viewer, float DeltaTime);

	/** Every stat for every row plus totals. */
	LIVEDEBUGVIEWCORE_API TSharedRef<FJsonObject> GetStatsJson(UWorld& World, UObject* Viewer) const;

	/** Table colours for row names. */
	static constexpr FColor SelectedRowColor = FColor(255, 255, 255);
	/** Out of the selection but still alive and sampled. */
	static constexpr FColor UnselectedRowColor = FColor(140, 140, 140);
	static constexpr FColor DeadRowColor = FColor(192, 192, 192);

private:
	struct FTimedValue
	{
		double Time = 0.0;
		double Value = 0.0;
	};

	struct FHistoryEntry
	{
		double Time = 0.0;
		FString Text;
	};

	struct FMetricState
	{
		bool bHasPrevious = false;

		/** What count changes are measured from; a number only replaces it once it differs by more than the tolerance. */
		FValue Previous;

		/** Hash of the last non-numeric value's exact identity, for "change" counts. Unset for numbers. */
		uint64 PreviousIdentityHash = 0;
		bool bHasPreviousIdentity = false;

		/** The last successfully evaluated value. */
		FValue Latest;

		/** In time order; may still start with values older than the window, which readers skip. */
		TArray<FTimedValue> Events;
		TArray<FTimedValue> Samples;

		/**
		 * History metrics: the latest values, oldest first, each with the time it began and its text truncated for display.
		 * Not limited by the window.
		 */
		TArray<FHistoryEntry> History;
		int64 TotalCount = 0;
		double LastEventTime = -1.0;
	};

	struct FTrackedRow
	{
		TWeakObjectPtr<UObject> Object;
		FString Name;
		double FirstSeenTime = 0.0;

		/** In the latest selection. */
		bool bSelected = false;
		double LastSelectedTime = 0.0;

		/** Its object was destroyed (at DeathTime); the row keeps its stats. */
		bool bDead = false;
		double DeathTime = 0.0;

		TArray<FMetricState> Metrics;
	};

	FEvalContext MakeContext(UWorld& World, UObject* Viewer) const;
	void SelectRows(const FEvalContext& Context);
	static void MarkDeadIfDestroyed(FTrackedRow& Row, double Now);
	void EvictRows(double Now);
	void Sample(const FEvalContext& Context);
	TMap<FString, FValue> BuildVariables(const FTrackedRow& Row, const FEvalContext& Context, bool bRecordErrors) const;
	TMap<FString, FValue> BuildTotals(const TArray<TMap<FString, FValue>>& RowVariables, const FEvalContext& Context) const;
	void EvaluateComputed(TMap<FString, FValue>& Variables, const FEvalContext& Context, bool bRecordErrors) const;
	void BuildTable(const FEvalContext& Context);
	FString FormatStat(const FString& Name, const FValue& Value) const;
	void RecordError(const FString& Message, double Time) const;

	FTrackerSpec Spec;
	TArray<FTrackedRow> Rows;

	/** Rows by object, kept in step with Rows. */
	TMap<TObjectKey<UObject>, int32> RowIndices;

	FViewResult Result;

	/** Mutable so const stat builders can record what went wrong while evaluating. */
	TUniquePtr<TrackerStats::FRecentErrors> Errors;

	TArray<FString> Columns;
	TMap<FString, FString> StatFormats;
	double StartTime = 0.0;
	double SecondsUntilSample = 0.0;
	double SecondsUntilSelect = 0.0;
	double SecondsUntilTable = 0.0;
};

} // namespace UE::LiveDebugView
