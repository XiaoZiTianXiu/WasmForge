// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraitCore/TraitEventList.h"

namespace UE::UAF
{
	void DecrementLifetimeAndPurgeExpired(FTraitEventList& EventList, FTraitEventList& OutputEventList)
	{
		// We remove expired events and modify the array in place to avoid heap churn
		const int32 NumInputEvents = EventList.Num();
		int32 InputEventWriteIndex = 0;

		for (int32 InputEventReadIndex = 0; InputEventReadIndex < NumInputEvents; ++InputEventReadIndex)
		{
			FAnimNextTraitEventPtr& Event = EventList[InputEventReadIndex];
			if (!Event->IsConsumed() && !Event->DecrementLifetime(OutputEventList))
			{
				// Event has not expired, swap it to keep it around
				Swap(EventList[InputEventWriteIndex++], Event);
			}
		}

		EventList.SetNum(InputEventWriteIndex, EAllowShrinking::Yes);
	}
}
