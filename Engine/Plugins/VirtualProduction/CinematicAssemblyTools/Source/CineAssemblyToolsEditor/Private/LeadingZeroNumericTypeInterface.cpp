// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LeadingZeroNumericTypeInterface.h"

FString FLeadingZeroNumericTypeInterface::ToString(const int32& Value) const
{
	const FNumberFormattingOptions NumberFormattingOptions = FNumberFormattingOptions()
		.SetUseGrouping(false)
		.SetMinimumIntegralDigits(MinimumIntegralDigits);

	return FastDecimalFormat::NumberToString(Value, ExpressionParser::GetLocalizedNumberFormattingRules(), NumberFormattingOptions);
}

TOptional<int32> FLeadingZeroNumericTypeInterface::FromString(const FString& InString, const int32& InExistingValue)
{
	// Convert the string to an integer using the base default type interface
	const TOptional<int32> Value = TDefaultNumericTypeInterface<int32>::FromString(InString, InExistingValue);

	// If the value was successfully parsed, update the minimum number of digits to match the length of the input string
	if (Value.IsSet())
	{
		MinimumIntegralDigits = InString.Len();
	}

	return Value;
}
