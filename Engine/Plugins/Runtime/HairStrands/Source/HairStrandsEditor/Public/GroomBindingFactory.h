// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "UObject/ObjectMacros.h"

#include "GroomBindingFactory.generated.h"

UCLASS(MinimalAPI)
class UGroomBindingFactory : public UFactory
{
	GENERATED_BODY()

public:
	UGroomBindingFactory();

	//~ Begin UFactory Interface
	virtual bool ShouldShowInNewMenu() const { return false;  } // Not shown in the Menu, only exposed for code/python access.
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	//~ End UFactory Interface
};



