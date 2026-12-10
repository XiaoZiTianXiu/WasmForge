// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

//~=============================================================================
// MaterialInstanceConstantFactoryNew
//~=============================================================================

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Factories/Factory.h"
#include "MaterialInstanceConstantFactoryNew.generated.h"

UCLASS(hidecategories=Object, collapsecategories,MinimalAPI)
class UMaterialInstanceConstantFactoryNew : public UFactory
{
	GENERATED_UCLASS_BODY()

	UPROPERTY()
	TObjectPtr<class UMaterialInterface> InitialParent;

	//~ Begin UFactory Interface
	UNREALED_API virtual UObject* FactoryCreateNew(UClass* Class,UObject* InParent,FName Name,EObjectFlags Flags,UObject* Context,FFeedbackContext* Warn) override;
	UNREALED_API virtual bool ShouldShowInNewMenu() const override;
	//~ Begin UFactory Interface	
};



