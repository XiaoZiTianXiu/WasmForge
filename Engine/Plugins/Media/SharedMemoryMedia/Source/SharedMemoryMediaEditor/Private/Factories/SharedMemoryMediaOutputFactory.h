// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "UObject/ObjectMacros.h"

#include "SharedMemoryMediaOutputFactory.generated.h"


/**
 * Implements a factory for USharedMemoryMediaOutput objects.
 */
UCLASS(hidecategories=Object)
class USharedMemoryMediaOutputFactory : public UFactory
{
	GENERATED_BODY()

public:

	USharedMemoryMediaOutputFactory();

	//~ UFactory Interface
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual uint32 GetMenuCategories() const override;
	virtual bool ShouldShowInNewMenu() const override;
};
