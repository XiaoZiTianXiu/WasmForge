// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Factories/Factory.h"
#include "RemoteControlPresetFactory.generated.h"

/**
 * Implements a factory for URemoteControlPreset objects.
 */
UCLASS(BlueprintType, hidecategories=Object)
class URemoteControlPresetFactory
	: public UFactory
{
	GENERATED_BODY()
public:
	URemoteControlPresetFactory();

	//~ Begin UFactory Interface
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ShouldShowInNewMenu() const override;
	virtual uint32 GetMenuCategories() const override;
	//~ End UFactory Interface
};
