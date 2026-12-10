// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Curves/RichCurve.h"
#include "HAL/Platform.h"
#include "Math/Vector2D.h"

#define UE_API DOODLESLATE_API

namespace UE::Doodle
{

struct FSlateToolContext;

/** How a stroke starts. See FSlateStrokeCapture::Start. */
struct FSlateStrokeStartParams
{
	/** Brush size of the stroke, in view box space */
	float BrushSize = 0.f;

	/** Multiple of the brush size at each pressure, once the stroke gets pressure. Null keeps the brush size. */
	const FRichCurve* SizeCurve = nullptr;
};

/** Gathers the points and pressures of a stroke as a tool is dragged */
struct FSlateStrokeCapture
{
	/**
	 * Starts a stroke at the context's point with the given params.
	 * Returns false if the context has no point.
	 */
	UE_API bool Start(const FSlateToolContext& InContext, const FSlateStrokeStartParams& InParams);

	/** Appends the context's intermediate points and then its point. Returns the index of the first point that changed, or INDEX_NONE if none did. */
	UE_API int32 AddContextPoints(const FSlateToolContext& InContext);

	/** Empties the stroke */
	UE_API void Reset();

	/** Returns the stroke scale for the given pressure, or 1 for a stroke without pressure */
	UE_API float GetStrokeScale(float InPressure) const;

	/** Returns true once the stroke got pressure */
	bool HasPressure() const
	{
		return bHasPressure;
	}

	float GetBrushSize() const
	{
		return BrushSize;
	}

	TConstArrayView<FVector2f> GetPoints() const
	{
		return Points;
	}

	/** Pressure at each point, from 0 to 1 */
	TConstArrayView<float> GetPressures() const
	{
		return Pressures;
	}

private:
	/** Appends a point and its pressure. Returns the index of the point that changed, or INDEX_NONE if none did. */
	int32 AddPoint(const FVector2f& InPoint, float InPressure);

	/** Multiple of the brush size at each pressure */
	FRichCurve SizeCurve;

	/** True once the stroke got pressure */
	bool bHasPressure = false;

	/** Brush size of the stroke, in view box space */
	float BrushSize = 0.f;

	/** Points of the stroke, in view box space */
	TArray<FVector2f> Points;

	/** Pressure of each point */
	TArray<float> Pressures;
};

} // UE::Doodle

#undef UE_API
