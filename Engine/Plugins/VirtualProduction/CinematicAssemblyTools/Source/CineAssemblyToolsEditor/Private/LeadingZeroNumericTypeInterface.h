// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/Input/NumericTypeInterface.h"

struct FLeadingZeroNumericTypeInterface : public TDefaultNumericTypeInterface<int32>
{
	FLeadingZeroNumericTypeInterface() = default;

	//~ Begin INumericTypeInterface overrides
	virtual FString ToString(const int32& Value) const override;
	virtual TOptional<int32> FromString(const FString& InString, const int32& InExistingValue) override;
	//~ End INumericTypeInterface overrides

private:
	int32 MinimumIntegralDigits = 1;
};