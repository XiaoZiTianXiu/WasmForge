// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "Templates/SubclassOf.h"

class UStateTreeSchema;

#include "IStateTreeSchemaProvider.generated.h"

UINTERFACE(MinimalAPI)
class UStateTreeSchemaProvider : public UInterface
{
	GENERATED_BODY()
};

/**
* Implementing this interface allows derived class to override the schema used to filter valid state trees for a FStateTreeReference.
* The state tree reference property needs to be marked with SchemaCanBeOverriden metatag.
* Ex:
*	UPROPERTY(EditAnywhere, Category = AI, meta=(Schema="/Script/GameplayStateTreeModule.StateTreeComponentSchema", SchemaCanBeOverriden))
*	FStateTreeReference StateTreeRef;
*/
class IStateTreeSchemaProvider
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UStateTreeSchema> GetSchema() const PURE_VIRTUAL(IStateTreeSchemaProvider::GetSchema(), return nullptr;)
};