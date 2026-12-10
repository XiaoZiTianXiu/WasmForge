// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "Templates/SubclassOf.h"
#include "StateTreeFactory.generated.h"

#define UE_API STATETREEEDITORMODULE_API

class UStateTreeSchema;

/**
 * Factory for UStateTree
 */

UCLASS(MinimalAPI)
class UStateTreeFactory : public UFactory
{
	GENERATED_UCLASS_BODY()

	//~ UFactory interface
	UE_API virtual bool ConfigureProperties() override;
	UE_API virtual UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
	//~ End of UFactory interface

	UE_API void SetSchemaClass(const TObjectPtr<UClass>& InSchemaClass);  

protected:
	
	UPROPERTY(EditInstanceOnly, Category = "StateTree")
	TSubclassOf<UStateTreeSchema> StateTreeSchemaClass;
};

#undef UE_API
