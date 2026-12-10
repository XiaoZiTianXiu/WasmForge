// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"

#include "CameraRigProxyAssetFactory.generated.h"

class UCameraRigProxyAsset;

/**
 * Implements a factory for UCameraRigProxyAsset objects.
 */
UCLASS(hidecategories=Object)
class UCameraRigProxyAssetFactory : public UFactory
{
	GENERATED_BODY()

	UCameraRigProxyAssetFactory(const FObjectInitializer& ObjectInitializer);

	// UFactory Interface
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual bool ConfigureProperties() override;
	virtual bool ShouldShowInNewMenu() const override;
};

