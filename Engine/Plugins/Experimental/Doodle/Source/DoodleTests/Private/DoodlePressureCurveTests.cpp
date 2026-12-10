// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/UnrealString.h"
#include "Curves/RichCurve.h"
#include "Misc/AutomationTest.h"
#include "Templates/Function.h"
#include "Templates/Tuple.h"
#include "Tools/DoodleSlatePressureCurve.h"
#include <limits>

namespace UE::Doodle
{
namespace Tests
{
namespace Private
{
namespace
{

/** Returns true if the curve's value never goes down as the pressure goes up */
bool IsNonDecreasing(TFunctionRef<float(float)> InEvaluate)
{
	constexpr int32 StepCount = 100;

	float PreviousValue = InEvaluate(0.f);
	for (int32 Step = 1; Step <= StepCount; ++Step)
	{
		const float Value = InEvaluate(static_cast<float>(Step) / StepCount);
		if (Value < PreviousValue)
		{
			return false;
		}
		PreviousValue = Value;
	}
	return true;
}

} // Anonymous namespace
} // Private

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDoodlePressureCurveTest, "VirtualProduction.Doodle.Tools.PressureCurve", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FDoodlePressureCurveTest::RunTest(const FString& InParameters)
{
	bool bResult = true;

	{
		const FRichCurve EmptyCurve;

		const float Pressures[] =
			{
				0.f,
				0.5f,
				1.f,
				-1.f,
				2.f,
				std::numeric_limits<float>::quiet_NaN()
			};

		for (float Pressure : Pressures)
		{
			bResult &= TestEqual(*FString::Printf(TEXT("An empty size curve keeps the full width at pressure %f"), Pressure), EvaluatePressureStrokeScale(EmptyCurve, Pressure), 1.f);
		}
	}

	{
		const FSlatePressureCurves Curves = MakeDefaultPressureCurves();

		const TPair<const FRichCurve*, const TCHAR*> SizeCurves[] =
			{
				{
					&Curves.BrushSize,
					TEXT("Default brush size curve")
				},
				{
					&Curves.EraserSize,
					TEXT("Default eraser size curve")
				},
			};

		for (const TPair<const FRichCurve*, const TCHAR*>& CurveAndName : SizeCurves)
		{
			const FRichCurve& Curve = *CurveAndName.Key;
			const TCHAR* CurveName = CurveAndName.Value;

			bResult &= TestEqual(*FString::Printf(TEXT("%s is thin at no pressure"), CurveName), EvaluatePressureStrokeScale(Curve, 0.f), 0.1f);
			bResult &= TestEqual(*FString::Printf(TEXT("%s is wide at full pressure"), CurveName), EvaluatePressureStrokeScale(Curve, 1.f), 1.5f);
			bResult &= TestTrue(*FString::Printf(TEXT("%s gets wider as pressure increases"), CurveName), Private::IsNonDecreasing(
				[&Curve](float InPressure)
				{
					return EvaluatePressureStrokeScale(Curve, InPressure);
				}));
		}
	}

	{
		// With linear extrapolation, only the clamp on the pressure keeps the scale at the end keys
		FRichCurve LinearCurve;
		LinearCurve.PreInfinityExtrap = RCCE_Linear;
		LinearCurve.PostInfinityExtrap = RCCE_Linear;
		LinearCurve.AddKey(0.f, 0.5f);
		LinearCurve.AddKey(1.f, 1.f);

		bResult &= TestEqual(TEXT("A pressure below 0 is clamped to 0"), EvaluatePressureStrokeScale(LinearCurve, -1.f), 0.5f);
		bResult &= TestEqual(TEXT("A pressure above 1 is clamped to 1"), EvaluatePressureStrokeScale(LinearCurve, 2.f), 1.f);
	}

	{
		FRichCurve OutOfRangeCurve;
		OutOfRangeCurve.AddKey(0.f, -1.f);
		OutOfRangeCurve.AddKey(1.f, 100.f);

		bResult &= TestEqual(TEXT("A size below the lowest stroke scale is clamped to it"), EvaluatePressureStrokeScale(OutOfRangeCurve, 0.f), MinStrokeScale);
		bResult &= TestEqual(TEXT("A size above the highest stroke scale is clamped to it"), EvaluatePressureStrokeScale(OutOfRangeCurve, 1.f), MaxStrokeScale);
	}

	{
		FRichCurve NaNCurve;
		NaNCurve.AddKey(0.f, std::numeric_limits<float>::quiet_NaN());

		bResult &= TestEqual(TEXT("A size that isn't finite keeps the full width"), EvaluatePressureStrokeScale(NaNCurve, 0.f), 1.f);
	}

	return bResult;
}

} // Tests
} // UE::Doodle

#endif // WITH_DEV_AUTOMATION_TESTS
