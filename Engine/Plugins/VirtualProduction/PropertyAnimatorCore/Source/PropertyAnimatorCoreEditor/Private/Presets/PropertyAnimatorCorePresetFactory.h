// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "PropertyAnimatorCorePresetFactory.generated.h"

class UPropertyAnimatorCorePresetBase;

UCLASS()
class UPropertyAnimatorCorePresetFactory : public UFactory
{
	GENERATED_BODY()

public:
	UPropertyAnimatorCorePresetFactory();

	//~ Begin UFactory
	virtual bool ConfigureProperties() override;
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InWarn) override;
	virtual UObject* FactoryCreateText(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, const TCHAR* InType, const TCHAR*& InBuffer, const TCHAR* InBufferEnd, FFeedbackContext* InWarn) override;
	virtual bool FactoryCanImport(const FString& InFilename) override;
	//~ End UFactory

	TSubclassOf<UPropertyAnimatorCorePresetBase> NewPresetClass;
};
