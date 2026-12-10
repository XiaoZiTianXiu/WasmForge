// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDsl/DslNumberText.h"

namespace UE::GraphDsl
{
	namespace
	{
		/** Finds the shortest decimal that reproduces Value. As in Python, values below 1e16 print
		 *  as plain digits rather than spellings such as "3e+01". */
		FString ShortestText(double Value, int32 MaxDigits, TFunctionRef<bool(const FString&)> Reproduces)
		{
			FString Best;
			for (int32 Digits = 1; Digits <= MaxDigits; ++Digits)
			{
				Best = FString::Printf(TEXT("%.*g"), Digits, Value);
				if (Reproduces(Best))
				{
					break;
				}
			}
			const int32 ExponentAt = Best.Find(TEXT("e"), ESearchCase::IgnoreCase);
			const int32 Exponent = ExponentAt == INDEX_NONE ? 0 : FCString::Atoi(*Best + ExponentAt + 1);
			if (Exponent > 0 && Exponent < 16)
			{
				// Expand the decimal found, not Value: a float's exact binary expansion is noisy.
				Best = FString::Printf(TEXT("%.0f"), FCString::Atod(*Best));
			}
			return Best;
		}

		// Fixed spellings, since printf's differ by platform.
		FString NonFiniteText(double Value)
		{
			return FMath::IsNaN(Value) ? TEXT("nan") : Value < 0.0 ? TEXT("-inf") : TEXT("inf");
		}
	}

	FString CanonicalFloatText(float Value)
	{
		if (!FMath::IsFinite(Value))
		{
			return NonFiniteText(Value);
		}
		return ShortestText(Value, 9, [Value](const FString& Text) { return FCString::Atof(*Text) == Value; });
	}

	double CanonicalFloat(float Value)
	{
		return FCString::Atod(*CanonicalFloatText(Value));
	}

	FString CanonicalDoubleText(double Value)
	{
		if (!FMath::IsFinite(Value))
		{
			return NonFiniteText(Value);
		}

		FString Best = ShortestText(Value, 17, [Value](const FString& Text) { return FCString::Atod(*Text) == Value; });

		// Ensure a Float literal stays a Float on reparse (integer-valued doubles like 1.0).
		if (!Best.Contains(TEXT(".")) && !Best.Contains(TEXT("e")) && !Best.Contains(TEXT("E")))
		{
			Best += TEXT(".0");
		}
		return Best;
	}
}
