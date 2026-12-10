// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AIController.h"
#include "GridPathAIController.generated.h"

UCLASS(Experimental)
class AGridPathAIController : public AAIController
{
	GENERATED_BODY()
public:
	AGridPathAIController(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
};