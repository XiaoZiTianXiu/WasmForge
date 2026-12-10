// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "BaseModifierGroup.generated.h"

/** Implements base logic to keep group names unique within a hierachy */
UCLASS(Abstract)
class VCAMEXTENSIONS_API UBaseModifierGroup : public UObject
{
	GENERATED_BODY()
public:

	UPROPERTY(EditAnywhere, Category = "Hierarchy")
	FName NodeName;

	//~ Begin UObject Interface
	virtual void PostInitProperties() override;
	//~ End UObject Interface
};
