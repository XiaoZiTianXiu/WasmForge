// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TextComponentTypes.h"

namespace UE::MovieScene
{

PRAGMA_DISABLE_DEPRECATION_WARNINGS
static TUniquePtr<FTextComponentTypes> GTextComponentTypes;
PRAGMA_ENABLE_DEPRECATION_WARNINGS

static bool GTextComponentTypesDestroyed = false;

PRAGMA_DISABLE_DEPRECATION_WARNINGS
FTextComponentTypes* FTextComponentTypes::Get()
{
	if (!GTextComponentTypes.IsValid())
	{
		check(!GTextComponentTypesDestroyed);
		GTextComponentTypes.Reset(new FTextComponentTypes);
	}
	return GTextComponentTypes.Get();
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

void FTextComponentTypes::Destroy()
{
	GTextComponentTypes.Reset();
	GTextComponentTypesDestroyed = true;
}

}
