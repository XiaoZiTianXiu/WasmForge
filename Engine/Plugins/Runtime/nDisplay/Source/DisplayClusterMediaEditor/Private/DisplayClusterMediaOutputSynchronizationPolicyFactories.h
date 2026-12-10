// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Factories/Factory.h"

#include "DisplayClusterMediaOutputSynchronizationPolicyFactories.generated.h"


/**
 * Factory for UDisplayClusterMediaSynchronizationPolicyEthernetBarrier objects.
 */
UCLASS(hidecategories=Object)
class UDisplayClusterMediaOutputSynchronizationPolicyEthernetBarrierFactory
	: public UFactory
{
	GENERATED_UCLASS_BODY()

public:
	//~ UFactory Interface
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual uint32 GetMenuCategories() const override;
	virtual bool ShouldShowInNewMenu() const override;
};


/**
 * Factory for UDisplayClusterMediaSynchronizationPolicyVblank objects.
 */
UCLASS(hidecategories = Object)
class UDisplayClusterMediaOutputSynchronizationPolicyVblankFactory
	: public UFactory
{
	GENERATED_UCLASS_BODY()

public:
	//~ UFactory Interface
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual uint32 GetMenuCategories() const override;
	virtual bool ShouldShowInNewMenu() const override;
};
