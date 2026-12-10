// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "Curves/RichCurve.h"
#include "GenericPlatform/ICursor.h"
#include "Math/Vector2D.h"
#include "Tools/DoodleSlateStrokeCapture.h"

#define UE_API DOODLESLATE_API

namespace UE::Doodle
{

struct FSlateToolContext;
struct FSlateToolPaintArgs;

/** Lists the type of free draw available */
enum class ESlateFreeDrawToolType : uint8
{
	Freeform,
	Lasso,
};

struct FSlateFreeDrawToolOptions
{
	/** Stroke opacity for lasso and free line */
	float StrokeOpacity = 1.f;
	/** Fill opacity for lassos */
	float FillOpacity = 0.f;
	/** Multiple of the brush size at each stylus pressure, for pressures from 0 to 1. A curve without keys or a default value keeps the brush size. */
	FRichCurve PressureSizeCurve;
};

/**
 * Tool that constantly gathers points 'freely' to form a primitive.
 * Free line and lasso are primitives that can be made from this tool.
 */
struct FSlateFreeDrawTool
{
	UE_API explicit FSlateFreeDrawTool(ESlateFreeDrawToolType InType, FSlateFreeDrawToolOptions InOptions);
	UE_API void OnStart(const FSlateToolContext& InContext);
	UE_API void OnUpdate(const FSlateToolContext& InContext);
	UE_API void OnCommit(const FSlateToolContext& InContext);
	UE_API void OnEnd(const FSlateToolContext& InContext);
	UE_API int32 OnPaint(const FSlateToolPaintArgs& InArgs) const;
	UE_API EMouseCursor::Type OnCursorQuery() const;

private:
	/** Number of Chaikin corner cutting passes applied to the raw points */
	static constexpr int32 SmoothIterations = 2;

	/** Gets the primitive count of the current free draw tool type */
	int32 GetPrimitiveCount(const FSlateToolContext& InContext) const;

	/** Rebuilds the smoothed points from the raw points. The first points [0, InUnchangedRawPointCount) remain unchanged. */
	void RebuildSmoothedPoints(const FSlateToolContext& InContext, int32 InUnchangedRawPointCount);

	/** Type of the free draw tool */
	ESlateFreeDrawToolType Type = ESlateFreeDrawToolType::Freeform;

	/** Additional draw options */
	FSlateFreeDrawToolOptions Options;

	/** Index to the added primitive */
	int32 Index = INDEX_NONE;

	/** Width of the stroke at its last point, under the cursor */
	float StrokeTipWidth = 0.f;

	/** Raw captured points and pressures of the stroke being drawn, before smoothing */
	FSlateStrokeCapture RawStroke;

	/**
	 * Points deriving from the raw points that got smoothed out, one entry per smoothing pass with the last holding the result.
	 * Stored as a class member to avoid per-update allocations.
	 */
	TArray<FVector2f> SmoothedPoints[SmoothIterations];

	/** Pressures of the smoothed points, smoothed alongside them. Unused for strokes drawn without pressure. */
	TArray<float> SmoothedPressures[SmoothIterations];

	/** Stroke scales the smoothed pressures map to. Stored as a class member to avoid per-update allocations. */
	TArray<float> SmoothedStrokeScales;
};

} // UE::Doodle

#undef UE_API
