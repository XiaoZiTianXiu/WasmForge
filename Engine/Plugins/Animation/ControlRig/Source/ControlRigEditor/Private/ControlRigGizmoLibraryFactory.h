// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Factories/Factory.h"
#include "ControlRigGizmoLibrary.h"
#include "ControlRigGizmoLibraryFactory.generated.h"

UCLASS(MinimalAPI, HideCategories=Object)
class UControlRigShapeLibraryFactory : public UFactory
{
	GENERATED_BODY()

public:
	UControlRigShapeLibraryFactory();

	// UFactory Interface
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	virtual FText GetDisplayName() const override;
	virtual uint32 GetMenuCategories() const override;
};

