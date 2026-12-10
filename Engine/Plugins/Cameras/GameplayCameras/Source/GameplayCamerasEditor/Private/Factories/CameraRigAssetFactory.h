// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"

#include "CameraRigAssetFactory.generated.h"

class UCameraRigAsset;

/**
 * Implements a factory for UCameraRigAsset objects.
 */
UCLASS(hidecategories=Object)
class UCameraRigAssetFactory : public UFactory
{
	GENERATED_BODY()

	UCameraRigAssetFactory(const FObjectInitializer& ObjectInitializer);

	// UFactory Interface
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ConfigureProperties() override;
	virtual bool ShouldShowInNewMenu() const override;
};

