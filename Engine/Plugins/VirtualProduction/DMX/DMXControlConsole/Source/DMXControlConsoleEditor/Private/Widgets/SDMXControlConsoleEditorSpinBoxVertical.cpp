// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Widgets/SDMXControlConsoleEditorSpinBoxVertical.h"


namespace UE::DMX::Private
{
	float SpinBoxVertComputeExponentSliderFraction(float FractionFilled, float StartFractionFilled, float SliderExponent)
	{
		if (FractionFilled <= StartFractionFilled)
		{
			float DeltaFraction = (StartFractionFilled - FractionFilled) / StartFractionFilled;
			float LeftFractionFilled = 1.0f - FMath::Pow(1.0f - DeltaFraction, SliderExponent);
			FractionFilled = StartFractionFilled - (StartFractionFilled * LeftFractionFilled);
		}
		else
		{
			float DeltaFraction = (FractionFilled - StartFractionFilled) / (1.0f - StartFractionFilled);
			float RightFractionFilled = 1.0f - FMath::Pow(1.0f - DeltaFraction, SliderExponent);
			FractionFilled = StartFractionFilled + (1.0f - StartFractionFilled) * RightFractionFilled;
		}
		return FractionFilled;
	}
}
