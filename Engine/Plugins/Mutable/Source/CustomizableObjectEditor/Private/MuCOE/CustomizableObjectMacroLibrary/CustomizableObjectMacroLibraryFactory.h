// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "CustomizableObjectMacroLibraryFactory.generated.h"


UCLASS()
class UCustomizableObjectMacroLibraryFactory : public UFactory
{
	GENERATED_BODY()

public:

	UCustomizableObjectMacroLibraryFactory();

	// UFactory Interface
	UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool CanCreateNew() const override;

};

