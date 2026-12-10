// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CustomizableSkeletalComponentPrivate.generated.h"

#define UE_API CUSTOMIZABLEOBJECT_API

class UCustomizableObjectInstanceUsage;

UCLASS(MinimalAPI)
class UCustomizableSkeletalComponentPrivate : public UObject
{
	GENERATED_BODY()

public:
	UE_API UCustomizableSkeletalComponentPrivate();
	
	UPROPERTY(Instanced)
	TObjectPtr<UCustomizableObjectInstanceUsage> InstanceUsage;
};

#undef UE_API
