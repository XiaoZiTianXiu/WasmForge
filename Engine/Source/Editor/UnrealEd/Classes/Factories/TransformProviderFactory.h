// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Factories/Factory.h"
#include "TransformProviderFactory.generated.h"

class UTransformProviderData;

UCLASS(MinimalAPI)
class UTransformProviderDataFactory : public UFactory
{
	GENERATED_UCLASS_BODY()

	/** The type of transform provider data that will be created */
	UPROPERTY(EditAnywhere, Category=CurveFactory)
	TSubclassOf<UTransformProviderData> ProviderDataClass;

	virtual bool ConfigureProperties() override;
	UNREALED_API virtual UObject* FactoryCreateNew(UClass* Class,UObject* InParent,FName Name,EObjectFlags Flags,UObject* Context,FFeedbackContext* Warn) override;
};