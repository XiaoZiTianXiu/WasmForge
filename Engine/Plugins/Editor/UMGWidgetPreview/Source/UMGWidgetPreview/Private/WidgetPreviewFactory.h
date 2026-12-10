// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"

#include "WidgetPreviewFactory.generated.h"

UCLASS(HideCategories = Object, CollapseCategories, MinimalAPI)
class UWidgetPreviewFactory : public UFactory
{
	GENERATED_BODY()

public:
	UWidgetPreviewFactory();
	
	//~ Begin UFactory
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	//~ End UFactory
};
