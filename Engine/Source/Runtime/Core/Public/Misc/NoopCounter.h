// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

/** Fake Thread safe counter, used to avoid cluttering code with ifdefs when counters are only used for debugging. */
class FNoopCounter
{
public:
	using IntegerType = int32;

	FNoopCounter() { }
	FNoopCounter( const FNoopCounter& Other ) { }
	FNoopCounter( int32 Value ) { }

	int32 Increment()
	{
		return 0;
	}

	int32 Add( int32 Amount )
	{
		return 0;
	}

	int32 Decrement()
	{
		return 0;
	}

	int32 Subtract( int32 Amount )
	{
		return 0;
	}

	int32 Set( int32 Value )
	{
		return 0;
	}

	int32 Reset()
	{
		return 0;
	}

	int32 GetValue() const
	{
		return 0;
	}
};
