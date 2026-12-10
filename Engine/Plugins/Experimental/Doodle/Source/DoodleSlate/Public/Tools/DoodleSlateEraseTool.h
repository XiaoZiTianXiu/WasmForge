// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Curves/RichCurve.h"
#include "GenericPlatform/ICursor.h"
#include "HAL/Platform.h"
#include "Misc/Guid.h"
#include "Tools/DoodleSlateStrokeCapture.h"

#define UE_API DOODLESLATE_API

namespace UE::Doodle
{

struct FEraserStyle;
struct FSlateToolContext;
struct FSlateToolPaintArgs;

struct FSlateEraseToolOptions
{
	/** Width of the eraser, in view box space */
	float Size = 0.f;

	/** Multiple of the size at each stylus pressure, for pressures from 0 to 1. A curve without keys or a default value keeps the size. */
	FRichCurve PressureSizeCurve;

	/** How much one stroke erases at most, from 0 to 1 */
	float Opacity = 1.f;

	/** Fraction of the radius that erases at full opacity, from 0 to 1 */
	float Hardness = 1.f;
};

/** Tool that erases the area it is dragged along from the primitives under it. The erased area moves with each primitive. */
struct FSlateEraseTool
{
	UE_API explicit FSlateEraseTool(FSlateEraseToolOptions InOptions);
	UE_API void OnStart(const FSlateToolContext& InContext);
	UE_API void OnUpdate(const FSlateToolContext& InContext);
	UE_API void OnCommit(const FSlateToolContext& InContext);
	UE_API void OnEnd(const FSlateToolContext& InContext);
	UE_API int32 OnPaint(const FSlateToolPaintArgs& InArgs) const;
	UE_API EMouseCursor::Type OnCursorQuery() const;

private:
	/** Adds the context's points to the path, and hides what the path covers */
	void AddContextPoints(const FSlateToolContext& InContext);

	/** Hides what the path covers from the given changed point on */
	void UpdateEraseMask(const FSlateToolContext& InContext, int32 InFirstChangedPointIndex);

	/** Returns the style of the eraser being dragged */
	FEraserStyle GetStyle() const;

	/** Returns the ids of the primitives under each segment of the path. The segment at an index ends at the point at that index, so the first is the first point on its own. */
	TArray<TArray<FGuid>> HitTestSegments(const FSlateToolContext& InContext) const;

	/** Erases the path from the primitives it was over */
	void Erase(const FSlateToolContext& InContext);

	FSlateEraseToolOptions Options;

	/** Id of the eraser being dragged, or invalid when not erasing */
	FGuid EraserId;

	/** Path the eraser is dragged along and the pressure at each of its points */
	FSlateStrokeCapture Stroke;

	/** Width of the eraser at the last point of the path, under the cursor */
	float TipWidth = 0.f;

	/** Whether the canvas' erase mask hides the path */
	bool bMaskingPath = false;
};

} // UE::Doodle

#undef UE_API
