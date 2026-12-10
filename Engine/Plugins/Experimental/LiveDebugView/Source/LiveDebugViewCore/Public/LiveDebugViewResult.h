// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "LiveDebugValue.h"
#include "LiveDebugViewSpec.h"
#include "Math/Color.h"
#include "Math/Vector.h"
#include "Serialization/Archive.h"
#include "UObject/WeakObjectPtr.h"

namespace UE::LiveDebugView
{

/** Most table views one result can carry; specs with more are rejected, and replication never sends more. */
constexpr int32 MaxTablesPerResult = 16;

/** Most rows of one table a client draws; replication sends no more, plus the TOTAL row. */
constexpr int32 MaxTableRowsDrawn = 40;

/** Longest header or cell text a client draws; longer ones are clipped, before sending too. */
constexpr int32 MaxCellCharactersDrawn = 48;

/** Text clipped to MaxCellCharactersDrawn, ending in "..." when it was longer. */
inline FString ClipTableText(const FString& Text)
{
	return Text.Len() > MaxCellCharactersDrawn ? Text.Left(MaxCellCharactersDrawn - 3) + TEXT("...") : Text;
}

enum class EShapeType : uint8
{
	Line,
	Arrow,
	Sphere,
	Cone,
	Circle,
	Point,
	Capsule,
	Box,
	Text
};

struct FShape
{
	EShapeType Type = EShapeType::Line;
	FVector A = FVector::ZeroVector;

	/** End point for lines and arrows; direction for cones; rotation (pitch, yaw, roll) for capsules and boxes. */
	FVector B = FVector::ZeroVector;

	/** Half size for boxes; only boxes send it. */
	FVector Extent = FVector::ZeroVector;

	/** Radius for spheres and circles; size for points. */
	float Radius = 0.0f;

	/** Length for cones; half height for capsules. */
	float Length = 0.0f;
	float HalfAngleDegrees = 0.0f;
	float Thickness = 0.0f;
	FColor Color = FColor::White;
	FString Text;
};

struct FTableCell
{
	FString Text;
	FColor Color = FColor::White;
};

struct FTableResult
{
	FString Title;
	EScreenAnchor Anchor = EScreenAnchor::TopRight;
	TArray<FString> Headers;

	/** Rows of cells; a row may have fewer cells than there are headers. */
	TArray<TArray<FTableCell>> Cells;

	/** The last row is a TOTAL over the others rather than a candidate. */
	bool bHasTotalRow = false;

	/** Rows left out of Cells before the TOTAL row, by replication; the table has Cells.Num() + NumOmittedRows rows. */
	int32 NumOmittedRows = 0;
};

struct FRow
{
	TWeakObjectPtr<UObject> Object;
	TArray<FValue> Values;
};

/** Everything one view or tracker produced on its latest evaluation, ready to draw. */
struct FViewResult
{
	/** Most errors kept; further distinct ones only count towards NumDroppedErrors. */
	static constexpr int32 MaxErrors = 50;

	TArray<FString> Columns;
	TArray<FRow> Rows;
	TArray<FShape> Shapes;
	TArray<FTableResult> Tables;
	TArray<FString> Errors;
	int32 NumDroppedErrors = 0;
	int32 CandidateCount = 0;
	double EvaluationMs = 0.0;
	bool bTruncated = false;

	void AddUniqueError(const FString& Context, const FString& Error)
	{
		if (Error.IsEmpty())
		{
			return;
		}
		FString Message = FString::Printf(TEXT("%s: %s"), *Context, *Error);
		if (Errors.Contains(Message))
		{
			return;
		}
		if (Errors.Num() >= MaxErrors)
		{
			++NumDroppedErrors;
			return;
		}
		Errors.Add(MoveTemp(Message));
	}
};

/**
 * Reads or writes the drawable parts of a result (shapes, tables, first errors, counts); rows hold server-only references.
 * Loading needs a sized archive such as FMemoryReader, and fails the archive on any count or length the data can't hold.
 */
LIVEDEBUGVIEWCORE_API void SerializeDrawable(FArchive& Ar, FViewResult& Result);

/** Writes what SerializeDrawable reads, without copying, up to MaxShapes; truncation puts TruncationNote first in errors. */
LIVEDEBUGVIEWCORE_API void SaveDrawable(FArchive& Ar, const FViewResult& Result, int32 MaxShapes, const FString& TruncationNote);

} // namespace UE::LiveDebugView
