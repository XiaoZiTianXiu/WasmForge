// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Hierarchies/BaseModifierGroup.h"

#include "Misc/Guid.h"

void UBaseModifierGroup::PostInitProperties()
{
	NodeName = FName(*FGuid::NewGuid().ToString());
	UObject::PostInitProperties();
}