// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraitCore/TraitEventLifetime.h"

namespace UE::UAF
{
	bool FTraitEventLifetime::Decrement()
	{
		if (IsInfinite())
		{
			// Event has infinite duration, we never expire
			return false;
		}
		else if (IsExpired())
		{
			// Event has already expired
			return true;
		}

		LifetimeCount--;
		return LifetimeCount == 0;
	}
}
