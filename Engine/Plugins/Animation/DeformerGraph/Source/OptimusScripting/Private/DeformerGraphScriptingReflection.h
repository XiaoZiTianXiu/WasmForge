// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"

namespace UE::OptimusScripting::Private
{
	/**
	 * Checks the OptimusCore classes and properties the subsystem reaches by name, as they are private to OptimusCore.
	 * @return A description of each one OptimusCore no longer has, or has with another type. Empty if all are found.
	 */
	TArray<FString> FindMissingReflectedMembers();
}
