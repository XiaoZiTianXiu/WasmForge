// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "LiveDebugExpression.h"
#include "UObject/WeakObjectPtr.h"

class UClass;

namespace UE::LiveDebugView
{

/** The spatial part of a selection, {"near": {"location": "$Viewer", "radius_m": 50}}. Applied before select.max. */
struct FNearSpec
{
	/** Where to measure from: a vector, actor or scene component, evaluated once with $Self = $Viewer. */
	FExpression Location;

	/** Metres; candidates further than this are skipped. 0 only orders nearest first. */
	double RadiusMeters = 0.0;
};

/** Which objects become rows. */
struct FSelectSpec
{
	/** Actor or component class (U/A prefix and Blueprint _C suffix optional). */
	FString ClassName;
	mutable TWeakObjectPtr<UClass> CachedClass;

	/** Keeps candidates whose object name contains this (case-sensitive). */
	FString NameContains;

	FNearSpec Near;

	/** Keeps candidates for which this is truthy ($Self = candidate); applied after near and before max. */
	FExpression Where;

	/** The single row is the viewer. */
	bool bViewerOnly = false;

	/** Most candidates kept, in the order found (nearest first with near). */
	int32 Max = 200;
};

struct FColumnSpec
{
	FString Name;
	FExpression Expression;
	FString Format;
};

struct FDatasetSpec
{
	FSelectSpec Select;
	FExpressionScope Lets;
	TArray<FColumnSpec> Columns;
	FString SortColumn;
	bool bSortDescending = false;
	int32 Limit = 50;
	double RateHz = 10.0;
};

enum class EViewType : uint8
{
	Table,
	Label,
	Line,
	Arrow,
	Sphere,
	Cone,
	Rings,
	Measure,
	Point,
	Capsule,
	Box
};

enum class EScreenAnchor : uint8
{
	TopLeft,
	TopRight,
	BottomLeft,
	BottomRight
};

enum class ERuleOperator : uint8
{
	Less,
	LessEqual,
	Greater,
	GreaterEqual,
	Equal,
	NotEqual
};

/** {"column": "Health", "lt": 30, "color": "Red"} */
struct FTableRuleSpec
{
	FString Column;
	ERuleOperator Operator = ERuleOperator::Less;
	FValue Operand;
	FColor Color = FColor::White;
};

struct FViewSpec
{
	EViewType Type = EViewType::Table;

	FString Title;
	EScreenAnchor Anchor = EScreenAnchor::TopRight;
	TArray<FTableRuleSpec> Rules;

	/** Shape inputs by name (from, to, center, radius, rotation, direction, color, ...). */
	TMap<FString, FExpression> Params;

	FTextTemplate Text;
	TArray<double> RadiiMeters;
	float Thickness = 2.0f;
	FColor DefaultColor = FColor::Green;
};

struct FDebugViewSpec
{
	FString Id;
	FDatasetSpec Dataset;
	TArray<FViewSpec> Views;

	/** The result depends on the viewer (viewer-only, near, or $Viewer reachable), so servers evaluate per viewer. */
	bool bUsesViewer = false;
};

enum class EMetricKind : uint8
{
	/** Counts transitions of the expression. */
	Count,
	/** Records the expression's value for min/mean/max/p95. */
	Sample,
	/** Records the latest few value changes with their times, regardless of the window. */
	History
};

enum class ECountMode : uint8
{
	/** Any change of value. */
	Change,
	/** Numbers going up, or bools turning true. */
	Rising,
	/** Numbers going down, or bools turning false. */
	Falling
};

struct FMetricSpec
{
	FString Name;
	EMetricKind Kind = EMetricKind::Count;
	ECountMode CountMode = ECountMode::Change;
	FExpression Expression;
	FString Format;

	/** History metrics: values kept, including the current one. */
	int32 HistoryLength = 8;
};

/** A column computed from metric stats, e.g. {"name": "misses", "expr": "shots - hits"}. */
struct FComputedSpec
{
	FString Name;
	FExpression Expression;
	FString Format;
};

/**
 * Accumulates metrics per row over time. Stats: count x, x_total, x_rate (/min), x_ago, x_amount; sample x, x_min, x_mean,
 * x_max, x_p95; history x, x_history ("A > B > C"), x_changes, x_ago.
 */
struct FTrackerSpec
{
	FString Id;
	FSelectSpec Select;
	FExpressionScope Lets;
	TArray<FMetricSpec> Metrics;
	TArray<FComputedSpec> Computed;
	double WindowSeconds = 10.0;
	double RateHz = 30.0;

	/** Most rows kept, including ones that left the selection; defaults to twice select.max, at least 200. */
	int32 MaxRows = 200;

	bool bShowTable = true;
	FString Title;
	EScreenAnchor Anchor = EScreenAnchor::TopLeft;
	TArray<FTableRuleSpec> Rules;

	/** Stats shown as columns; empty shows each metric's main stats and every computed column. */
	TArray<FString> ShowColumns;

	/** $Viewer is reachable from the selection, a metric or a computed column, so servers track per viewer. */
	bool bUsesViewer = false;
};

/** Parses a tracker spec, collecting every error prefixed with its JSON path. */
LIVEDEBUGVIEWCORE_API bool ParseTrackerSpec(const FString& Json, FTrackerSpec& OutSpec, TArray<FString>& OutErrors);

/** 16-byte samples a full tracker holds: every row's window samples per metric, plus history metrics' kept values. */
LIVEDEBUGVIEWCORE_API double GetTrackerSampleCost(const FTrackerSpec& Spec);

/** When several rules match a cell, the last matching rule's color wins. */
LIVEDEBUGVIEWCORE_API bool DoesRuleMatch(const FTableRuleSpec& Rule, const FValue& Value);

/** Parses a view spec (dataset nested under "dataset" or top level), collecting every error with its JSON path. */
LIVEDEBUGVIEWCORE_API bool ParseViewSpec(const FString& Json, FDebugViewSpec& OutSpec, TArray<FString>& OutErrors);

/** Parses only the dataset part. */
LIVEDEBUGVIEWCORE_API bool ParseDatasetSpec(const FString& Json, FDatasetSpec& OutDataset, TArray<FString>& OutErrors);

LIVEDEBUGVIEWCORE_API const TCHAR* GetViewTypeName(EViewType ViewType);

} // namespace UE::LiveDebugView
