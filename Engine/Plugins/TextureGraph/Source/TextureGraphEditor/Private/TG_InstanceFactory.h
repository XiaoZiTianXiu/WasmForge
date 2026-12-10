// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Factories/Factory.h"
#include "TG_InstanceFactory.generated.h"


UCLASS()
class UTG_InstanceFactory : public UFactory
{
	GENERATED_BODY()
public:
	UPROPERTY()
	TObjectPtr<class UTextureGraphBase> InitialParent;
	
	UTG_InstanceFactory();
	UObject* FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn);
};
