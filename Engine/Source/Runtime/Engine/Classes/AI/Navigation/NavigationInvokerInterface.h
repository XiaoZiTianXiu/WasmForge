// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AI/Navigation/NavigationTypes.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Interface.h"

#include "NavigationInvokerInterface.generated.h"

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UNavigationInvokerInterface : public UInterface
{
	GENERATED_UINTERFACE_BODY()
};

class INavigationInvokerInterface
{
	GENERATED_IINTERFACE_BODY()

	/** Called to retrieve the center of the area that require navmesh. Must be implemented by child class. */
	virtual FVector GetNavigationInvokerLocation() const PURE_VIRTUAL(, return FNavigationSystem::InvalidLocation;);
};
