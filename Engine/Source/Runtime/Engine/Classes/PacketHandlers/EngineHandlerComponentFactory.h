// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "HandlerComponentFactory.h"

#include "EngineHandlerComponentFactory.generated.h"

class HandlerComponent;

/**
 * Factory class for loading HandlerComponent's contained within Engine
 */
UCLASS()
class UEngineHandlerComponentFactory : public UHandlerComponentFactory
{
	GENERATED_UCLASS_BODY()

public:
	virtual TSharedPtr<HandlerComponent> CreateComponentInstance(FString& Options) override;
};
