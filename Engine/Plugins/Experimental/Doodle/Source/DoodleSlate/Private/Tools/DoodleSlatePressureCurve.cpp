// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/DoodleSlatePressureCurve.h"
#include "Math/UnrealMathUtility.h"

namespace UE::Doodle
{

FSlatePressureCurves MakeDefaultPressureCurves()
{
	FSlatePressureCurves Curves;

	Curves.BrushSize.AddKey(0.f, 0.1f);
	Curves.BrushSize.AddKey(1.f, 1.5f);

	Curves.EraserSize.AddKey(0.f, 0.1f);
	Curves.EraserSize.AddKey(1.f, 1.5f);

	return Curves;
}

float EvaluatePressureStrokeScale(const FRichCurve& InCurve, float InPressure)
{
	const float StrokeScale = InCurve.Eval(FMath::Clamp(InPressure, 0.f, 1.f), /*InDefaultValue*/1.f);

	// A curve key that isn't finite keeps the brush size
	return FMath::IsFinite(StrokeScale) ? FMath::Clamp(StrokeScale, MinStrokeScale, MaxStrokeScale) : 1.f;
}

} // UE::Doodle
