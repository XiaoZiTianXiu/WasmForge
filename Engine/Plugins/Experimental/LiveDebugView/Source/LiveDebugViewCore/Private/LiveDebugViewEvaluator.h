// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LiveDebugViewResult.h"
#include "LiveDebugViewSpec.h"

class UObject;
class UWorld;

namespace UE::LiveDebugView
{

struct FSelection
{
	TArray<UObject*> Objects;

	/** Per object, the lets select.where already evaluated for it, for the row to reuse. */
	TArray<FNamedValueCache> LetValues;

	int32 CandidateCount = 0;
	bool bTruncated = false;
};

/** Picks the rows for a dataset: class, name, near/radius (nearest first), where, max. */
FSelection SelectObjects(const FSelectSpec& Select, const FEvalContext& Context, FViewResult& OutErrors);

/**
 * Evaluates a dataset's rows and columns for one viewer, then sorts and limits them. Only the sort column is evaluated
 * for every candidate; other columns only for rows that survive the limit. Each let is evaluated at most once per row.
 */
void EvaluateDataset(const FDatasetSpec& Dataset, UWorld& World, UObject* Viewer, FViewResult& OutResult);

/** Evaluates a view spec for one viewer: its dataset, then the tables and shapes each of its views builds from the rows. */
void EvaluateView(const FDebugViewSpec& Spec, UWorld& World, UObject* Viewer, FViewResult& OutResult);

} // namespace UE::LiveDebugView
