// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SubclassOf.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/InstancedStructContainer.h"
#include "StructUtils/PropertyBag.h"
#include "StructUtils/UserDefinedStruct.h"
#include "StructReinstancerTests.generated.h"

namespace UE::StructUtils::Private
{
USTRUCT()
struct FTestStructThatContainsStruct
{
	GENERATED_BODY()

	UPROPERTY()
	FVector Vect = FVector::ZeroVector;

	UPROPERTY()
	FInstancedStruct InstancedStruct;

	UPROPERTY()
	FInstancedStructContainer InstancedStructContainer;

	UPROPERTY()
	FInstancedPropertyBag InstancedPropertyBag;
};

UCLASS()
class UTestObjectThatContainsStructBase : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FVector Vect = FVector::ZeroVector;

	UPROPERTY()
	FTestStructThatContainsStruct Container;

	UPROPERTY()
	FInstancedStruct InstancedStruct;

	UPROPERTY()
	FInstancedStructContainer InstancedStructContainer;

	UPROPERTY()
	FInstancedPropertyBag InstancedPropertyBag;
};

UCLASS()
class UTestObjectThatContainsStruct : public UTestObjectThatContainsStructBase
{
	GENERATED_BODY()
};
}