// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "GraphDsl/GraphDslDiffPlanner.h"
#include "GraphDslScopeModel.h"
#include "Templates/Function.h"

namespace UE::GraphDsl::Private
{
	// Delta groups assembled in the safe application order shown by AppendTo.
	struct FDeltaBuckets
	{
		TArray<FGraphDslDelta> ReLowers;
		TArray<FGraphDslDelta> Creates;
		TArray<FGraphDslDelta> Renames;
		TArray<FGraphDslDelta> Values;
		TArray<FGraphDslDelta> Disconnects;
		TArray<FGraphDslDelta> Connects;
		TArray<FGraphDslDelta> Deletes;

		void AppendTo(TArray<FGraphDslDelta>& OutDeltas)
		{
			OutDeltas.Append(MoveTemp(ReLowers));
			OutDeltas.Append(MoveTemp(Creates));
			OutDeltas.Append(MoveTemp(Renames));
			/** Disconnects precede value changes so an edge-to-literal edit never temporarily gives a
			 * pin both a connection and a literal. Literal-to-edge edits already clear the value before
			 * connecting the edge. */
			OutDeltas.Append(MoveTemp(Disconnects));
			OutDeltas.Append(MoveTemp(Values));
			OutDeltas.Append(MoveTemp(Connects));
			OutDeltas.Append(MoveTemp(Deletes));
		}

		// Merge local results while preserving order within each delta kind.
		void Absorb(FDeltaBuckets&& Other)
		{
			ReLowers.Append(MoveTemp(Other.ReLowers));
			Creates.Append(MoveTemp(Other.Creates));
			Renames.Append(MoveTemp(Other.Renames));
			Values.Append(MoveTemp(Other.Values));
			Disconnects.Append(MoveTemp(Other.Disconnects));
			Connects.Append(MoveTemp(Other.Connects));
			Deletes.Append(MoveTemp(Other.Deletes));
		}
	};

	/** Diffs one scope into incremental operations. Ambiguous changes return false so the caller can
	 * safely rebuild the scope. Comment-box changes request a final reconciliation instead. Existing
	 * nodes use stable IDs; nodes created by the plan use temporary names. */
	bool DiffScope(
		const FString& EntryName,
		const FString& EntryHead,
		const FScopeModel& Base,
		const FScopeModel& New,
		const TArray<FString>& ValueFormHeads,
		TFunctionRef<bool(const FString& NodeType, const FString& Key)> IsDeterminingKey,
		bool bBaselineHadPositions,
		bool bExecStatementBodies,
		bool bWireValueForms,
		FDeltaBuckets& OutBuckets,
		FGraphDslEntryReconcile& OutReconcile,
		bool& bOutNeedsReconcile,
		FString& OutFallbackReason);
}
