// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TedsTypedElementBridgeInterface.h"
#include "Elements/Interfaces/TypedElementSelectionInterface.h"
#include "UObject/Object.h"
#include "ChaosVDSelectionInterface.generated.h"

/**
 * CVD Custom Selection Interface. We don't have any specific implementation overrides yet
 */
UCLASS(MinimalAPI)
class UChaosVDSelectionInterface : public UObject, public ITypedElementSelectionInterface
{
	GENERATED_BODY()
};

UCLASS(MinimalAPI)
class UChaosVDTedsTypedElementBridgeInterface : public UObject, public ITedsTypedElementBridgeInterface
{
	GENERATED_BODY()
public:
	virtual FTedsRowHandle GetRowHandle(const FTypedElementHandle& InElementHandle) const override;
};