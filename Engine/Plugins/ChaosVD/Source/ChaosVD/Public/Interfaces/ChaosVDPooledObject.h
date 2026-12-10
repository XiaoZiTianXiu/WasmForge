// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "ChaosVDPooledObject.generated.h"

UINTERFACE(MinimalAPI)
class UChaosVDPooledObject : public UInterface
{
	GENERATED_BODY()
};

/**
 * Interface used by any object that can be pooled
 */
class IChaosVDPooledObject
{
	GENERATED_BODY()

public:
	virtual void OnAcquired() PURE_VIRTUAL(IChaosVDPooledObject::OnAcquired)
	virtual void OnDisposed() PURE_VIRTUAL(IChaosVDPooledObject::OnDisposed)
};
