// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaSnapPoint.h"
#include "UObject/Interface.h"
#include "IAvaSnapPointGenerator.generated.h"

UINTERFACE(MinimalAPI, Blueprintable)
class UAvaSnapPointGenerator : public UInterface
{
	GENERATED_BODY()
};

class IAvaSnapPointGenerator
{
	GENERATED_BODY()

public:
	virtual TArray<FAvaSnapPoint> GetLocalSnapPoints() const = 0;
};
