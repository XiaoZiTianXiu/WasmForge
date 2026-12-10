// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "FileMediaOutputFactory.generated.h"

#define UE_API MEDIAIOEDITOR_API

/**
 * Implements a factory for UFileMediaOutput objects.
 */
UCLASS(MinimalAPI)
class UFileMediaOutputFactory : public UFactory
{
	GENERATED_UCLASS_BODY()

public:
	UE_API virtual UObject* FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn) override;
};

#undef UE_API
