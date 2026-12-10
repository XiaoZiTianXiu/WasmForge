// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraitCore/TraitEvent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TraitEvent)

bool FAnimNextTraitEvent::DecrementLifetime(UE::UAF::FTraitEventList& OutputEventList)
{
	const bool bExpired = Lifetime.Decrement();
	if (bExpired)
	{
		OnExpired(OutputEventList);
	}

	return bExpired;
}
