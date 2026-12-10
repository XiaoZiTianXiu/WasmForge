// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"

#include "DMXLibraryFactory.generated.h"

class UDMXLibrary;


UCLASS()
class DMXEDITOR_API UDMXLibraryFactory 
	: public UFactory
{
	GENERATED_BODY()
public:
	UDMXLibraryFactory();

	//~ Begin UFactory Interface
	virtual FText GetDisplayName() const override { return FText::FromString(TEXT("DMX Library")); }
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	uint32 GetMenuCategories() const override;
	//~ Begin UFactory Interface	
};
