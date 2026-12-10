// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Templates/SharedPointerFwd.h"

class FProperty;
struct FPropertyBagPropertyDesc;
struct FRemoteControlProperty;

namespace UE::RCControllers
{
	/**
	 * Determines whether a controller can be created from a given property desc explicitly
	 * Explicit meaning that it won't use IsChildOf or recurse up its Super Types for Object/Struct properties
	 */
	bool CanCreateControllerFromPropertyDesc(const FPropertyBagPropertyDesc& InPropertyDesc);

	/**
	 * Determines whether a controller can be created from a given property entity explicitly
	 * Explicit meaning that it won't use IsChildOf or recurse up its Super Types for Object/Struct properties
	 */
	REMOTECONTROLLOGIC_API bool CanCreateControllerFromEntity(const TSharedPtr<const FRemoteControlProperty>& InPropertyEntity);

	/**
	 * Determines whether a controller can be created from a given property type explicitly
	 * Explicit meaning that it won't use IsChildOf or recurse up its Super Types for Object/Struct properties
	 */
	REMOTECONTROLLOGIC_API bool CanCreateControllerFromProperty(const FProperty* InProperty);
};
