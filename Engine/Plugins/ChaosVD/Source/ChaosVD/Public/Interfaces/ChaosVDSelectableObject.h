// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "ChaosVDSelectableObject.generated.h"

UINTERFACE(MinimalAPI)
class UChaosVDSelectableObject : public UInterface
{
	GENERATED_BODY()
};

/**
 * Interface used for any object that can be selected in CVD and need to process selection events performed on it.
 */
class IChaosVDSelectableObject
{
	GENERATED_BODY()

public:
	virtual void HandleSelected() PURE_VIRTUAL(IChaosVDSelectionAware::HandleSelected);
	virtual void HandleDeSelected() PURE_VIRTUAL(IChaosVDSelectionAware::HandleUnSelected);
};
