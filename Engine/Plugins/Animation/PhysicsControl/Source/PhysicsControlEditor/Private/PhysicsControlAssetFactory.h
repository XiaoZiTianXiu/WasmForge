// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "PhysicsControlAssetFactory.generated.h"

UCLASS()
class UPhysicsControlAssetFactory : public UFactory
{
	GENERATED_BODY()
public:
	UPhysicsControlAssetFactory(const FObjectInitializer& ObjectInitializer);
	UObject* FactoryCreateNew(
		UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn);
};
