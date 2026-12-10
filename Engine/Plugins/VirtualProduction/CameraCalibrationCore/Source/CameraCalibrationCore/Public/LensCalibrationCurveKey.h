// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/EnumAsByte.h"
#include "Curves/RichCurve.h"
#include "UObject/ObjectMacros.h"

#include "LensCalibrationCurveKey.generated.h"

/** Includes the native no-tangent mode, which ERichCurveTangentMode hides from scripting. */
UENUM(meta = (PythonType))
enum class ELensCurveTangentMode : uint8
{
	Auto = 0,
	User = 1,
	Break = 2,
	None = 3,
	SmartAuto = 4,
};

/** Script-friendly copy of the engine's FRichCurveKey, including all tangent modes. */
USTRUCT(meta = (PythonType))
struct FLensCalibrationCurveKey
{
	GENERATED_BODY()

	FLensCalibrationCurveKey() = default;
	/** Copies attributes from an engine curve key. */
	CAMERACALIBRATIONCORE_API explicit FLensCalibrationCurveKey(const FRichCurveKey& InKey);
	/** Converts the attributes to an engine curve key. */
	CAMERACALIBRATIONCORE_API FRichCurveKey ToRichCurveKey() const;

	/** Curve input at this key. */
	UPROPERTY(meta = (PythonReadWrite))
	float Time = 0.0f;

	/** Stored curve value, including the exact Euler angle for nodal rotation. */
	UPROPERTY(meta = (PythonReadWrite))
	float Value = 0.0f;

	/** Interpolation from this key to the next. */
	UPROPERTY(meta = (PythonReadWrite))
	TEnumAsByte<ERichCurveInterpMode> InterpMode = RCIM_Linear;

	/** How the arrive and leave tangents are controlled. */
	UPROPERTY(meta = (PythonReadWrite))
	ELensCurveTangentMode TangentMode = ELensCurveTangentMode::Auto;

	/** Which tangents use explicit weights. */
	UPROPERTY(meta = (PythonReadWrite))
	TEnumAsByte<ERichCurveTangentWeightMode> TangentWeightMode = RCTWM_WeightedNone;

	/** Slope approaching this key. */
	UPROPERTY(meta = (PythonReadWrite))
	float ArriveTangent = 0.0f;

	/** Slope leaving this key. */
	UPROPERTY(meta = (PythonReadWrite))
	float LeaveTangent = 0.0f;

	/** Weight of the arrive tangent when enabled. */
	UPROPERTY(meta = (PythonReadWrite))
	float ArriveTangentWeight = 0.0f;

	/** Weight of the leave tangent when enabled. */
	UPROPERTY(meta = (PythonReadWrite))
	float LeaveTangentWeight = 0.0f;
};
