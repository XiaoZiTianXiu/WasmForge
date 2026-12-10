// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "IOptimusPersistentBufferProvider.generated.h"


class FOptimusPersistentBufferPool;

UINTERFACE(MinimalAPI)
class UOptimusPersistentBufferProvider :
	public UInterface
{
	GENERATED_BODY()
};


class IOptimusPersistentBufferProvider
{
	GENERATED_BODY()

public:
	virtual void SetBufferPool(TSharedPtr<FOptimusPersistentBufferPool> InBufferPool) = 0;
};
