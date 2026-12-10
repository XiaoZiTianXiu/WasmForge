// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "UIActionBindingHandle.h"

#include "CommonBoundActionButtonInterface.generated.h"

UINTERFACE(MinimalAPI)
class UCommonBoundActionButtonInterface : public UInterface
{
	GENERATED_BODY()
};

/**
 * Interface for runtime bindable action buttons. Allows button widget to be used by CommonBoundActionBar.
 */
class ICommonBoundActionButtonInterface
{
	GENERATED_BODY()

public:
	virtual void SetRepresentedAction(FUIActionBindingHandle InBindingHandle) = 0;
};
