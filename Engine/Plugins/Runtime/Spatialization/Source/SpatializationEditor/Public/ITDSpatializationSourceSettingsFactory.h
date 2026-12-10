// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAudioExtensionPlugin.h"
#include "AssetToolsModule.h"
#include "Factories/Factory.h"
#include "ITDSpatializationSourceSettingsFactory.generated.h"

UCLASS(MinimalAPI, hidecategories = Object)
class UITDSpatializationSettingsFactory : public UFactory
{
	GENERATED_UCLASS_BODY()

		virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context,
			FFeedbackContext* Warn) override;

	virtual uint32 GetMenuCategories() const override;
};

