// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"

#include "CameraVariableCollectionFactory.generated.h"

class UCameraVariableCollection;

/**
 * Implements a factory for camera variable collections.
 */
UCLASS(hidecategories=Object)
class UCameraVariableCollectionFactory : public UFactory
{
	GENERATED_BODY()

public:

	UCameraVariableCollectionFactory(const FObjectInitializer& ObjectInit);

	// UFactory Interface
	virtual FText GetDisplayName() const override;
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
};

