// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "EditableComputeGraphFactory.generated.h"

UCLASS(hidecategories = Object)
class UEditableComputeGraphFactory : public UFactory
{
	GENERATED_BODY()

	UEditableComputeGraphFactory();

	//~ Begin UFactory Interface.
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	//~ End UFactory Interface.
};
