// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/** This class represents an FieldSystem Actor. */

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Field/FieldSystem.h"
#include "Field/FieldSystemNodes.h"
#include "UObject/ObjectMacros.h"

#include "FieldSystemActor.generated.h"

class UFieldSystemComponent;

UCLASS(meta=(ChildCanTick), MinimalAPI)
class AFieldSystemActor: public AActor
{
	GENERATED_UCLASS_BODY()

public:

	/* FieldSystemComponent */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = Field, meta = (ExposeFunctionCategories = "Components|FieldSystem", AllowPrivateAccess = "true"))
	TObjectPtr<UFieldSystemComponent> FieldSystemComponent;
	UFieldSystemComponent* GetFieldSystemComponent() const { return FieldSystemComponent; }
	FIELDSYSTEMENGINE_API virtual void OnConstruction(const FTransform& Transform) override;
};
