// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "SoundTimecodeOffset.generated.h"

USTRUCT()
struct FSoundTimecodeOffset
{
	GENERATED_BODY()

	UPROPERTY()
	double NumOfSecondsSinceMidnight = 0.0;

	constexpr bool operator==(const FSoundTimecodeOffset& InRhs) const
	{
		// We largely only care about the 0 case, so double equality is ok.
		return NumOfSecondsSinceMidnight == InRhs.NumOfSecondsSinceMidnight;
	}
};
