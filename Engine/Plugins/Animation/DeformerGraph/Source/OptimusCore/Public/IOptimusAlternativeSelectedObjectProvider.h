// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "IOptimusAlternativeSelectedObjectProvider.generated.h"


UINTERFACE(MinimalAPI)
class UOptimusAlternativeSelectedObjectProvider :
	public UInterface
{
	GENERATED_BODY()
};


class IOptimusAlternativeSelectedObjectProvider
{
	GENERATED_BODY()

public:
	virtual UObject* GetObjectToShowWhenSelected() const = 0;
};
