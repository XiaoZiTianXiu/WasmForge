// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "IOptimusDeformerInstanceAccessor.generated.h"


class UOptimusDeformerInstance;

UINTERFACE(MinimalAPI)
class UOptimusDeformerInstanceAccessor :
	public UInterface
{
	GENERATED_BODY()
};


class IOptimusDeformerInstanceAccessor
{
	GENERATED_BODY()

public:
	virtual void SetDeformerInstance(UOptimusDeformerInstance* InInstance) = 0;
};
