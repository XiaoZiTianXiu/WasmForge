// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "Templates/SubclassOf.h"
#include "ActorModifierCoreBlueprintFactory.generated.h"

class UActorModifierCoreBlueprintBase;

/** Factory responsible to create a UActorModifierCoreBlueprint object */
UCLASS()
class UActorModifierCoreBlueprintFactory : public UFactory
{
	GENERATED_BODY()

public:
	UActorModifierCoreBlueprintFactory();

	//~ Begin UFactory
	virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InWarn, FName InCallingContext) override;
	//~ End UFactory

	UPROPERTY()
	TSubclassOf<UActorModifierCoreBlueprintBase> ParentClass;
};
