// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Actor.h"

#include "DataValidationTestActor.generated.h"

class UBillboardComponent;

UCLASS(showcategories=(HLOD, WorldPartition, DataLayers, Transformation))
class ADataValidationTestActor : public AActor
{
    GENERATED_BODY()

public:
	ADataValidationTestActor(const FObjectInitializer& ObjectInitializer);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Validation")
    bool bPassValidation = false;

#if WITH_EDITOR
    EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif

	UPROPERTY()
	TObjectPtr<UBillboardComponent> SpriteComponent;
};