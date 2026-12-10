// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"

#include "CaptureDataFactory.generated.h"


//////////////////////////////////////////////////////////////////////////
// UMeshCaptureDataFactory

UCLASS(hidecategories=Object)
class UMeshCaptureDataFactory
	: public UFactory
{
	GENERATED_BODY()

public:
	//~ UFactory Interface
	UMeshCaptureDataFactory();

	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InWarn) override;
};

//////////////////////////////////////////////////////////////////////////
// UFootageCaptureDataFactory

UCLASS(hideCategories=Object)
class UFootageCaptureDataFactory
	: public UFactory
{
	GENERATED_BODY()

public:
	//~ UFactory Interface
	UFootageCaptureDataFactory();

	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InWarn) override;
};