// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "SoundSimpleFactory.generated.h"

class USoundWave;

UCLASS(hidecategories = Object, MinimalAPI)
class USoundSimpleFactory : public UFactory
{
	GENERATED_UCLASS_BODY()

	//~ Begin UFactory Interface
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	//~ Begin UFactory Interface	

	/** Sound waves to create the simple sound with */
	UPROPERTY()
	TArray<TObjectPtr<USoundWave>> SoundWaves;
};

