// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StateTreeConditionBase.h"

#include "StateTreeAIConditionBase.generated.h"

// Base class of all AI condition that expect to be run on an AIController or derived class 
USTRUCT(meta = (Hidden, Category = "AI"))
struct FStateTreeAIConditionBase : public FStateTreeConditionBase
{
	GENERATED_BODY()
};