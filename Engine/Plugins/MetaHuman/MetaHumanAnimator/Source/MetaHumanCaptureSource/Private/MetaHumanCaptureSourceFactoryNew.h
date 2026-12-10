// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "UObject/ObjectMacros.h"

#include "MetaHumanCaptureSourceFactoryNew.generated.h"

UCLASS(HideCategories = Object)
class UMetaHumanCaptureSourceFactoryNew
	: public UFactory
{
	GENERATED_BODY()

public:
	UMetaHumanCaptureSourceFactoryNew();

	//~Begin UFactory interface
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* Context, FFeedbackContext* Warn) override;
	virtual FText GetToolTip() const override;
	//~End UFactory interface
};

UCLASS(HideCategories = Object)
class UMetaHumanCaptureSourceSyncFactoryNew
	: public UFactory
{
	GENERATED_BODY()

public:
	UMetaHumanCaptureSourceSyncFactoryNew();

	//~ UFactory interface
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InWarn) override;
};