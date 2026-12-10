// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Curves/RichCurve.h"
#include "HAL/Platform.h"

#define UE_API DOODLESLATE_API

namespace UE::Doodle
{

/** Lowest stroke scale a pressure maps to */
inline constexpr float MinStrokeScale = 0.1f;

/** Highest stroke scale a pressure maps to */
inline constexpr float MaxStrokeScale = 10.f;

/** Curves that map stylus pressure, from 0 to 1, to how strokes are drawn */
struct FSlatePressureCurves
{
	/** Multiple of the brush size at each pressure */
	FRichCurve BrushSize;

	/** Multiple of the eraser size at each pressure */
	FRichCurve EraserSize;
};

/** Makes the curves strokes are drawn with by default */
UE_API FSlatePressureCurves MakeDefaultPressureCurves();

/** Returns the stroke scale the pressure (0 to 1) maps to on the given curve, from MinStrokeScale to MaxStrokeScale. A curve without keys returns its default value, or 1 when it has none. */
UE_API float EvaluatePressureStrokeScale(const FRichCurve& InCurve, float InPressure);

} // UE::Doodle

#undef UE_API
