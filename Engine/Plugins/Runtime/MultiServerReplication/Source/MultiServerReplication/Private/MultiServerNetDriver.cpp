// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MultiServerNetDriver.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MultiServerNetDriver)

void UMultiServerNetDriver::SetWorld(UWorld* InWorld)
{
	Super::SetWorld(InWorld);

	// Unsubscribe from world tick events, these drivers are ticked manually outside of the normal world tick.
	UnregisterTickEvents(InWorld);
}