// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ObjectToolsetTestFixtures.generated.h"

/** Nested struct used by UObjectToolsetTestContainerObject::StructProp. */
USTRUCT(BlueprintType)
struct FObjectToolsetTestStruct
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "ObjectToolsetTest")
	FString Name;
};

/** Element struct used by UObjectToolsetTestContainerObject::OuterArray. */
USTRUCT(BlueprintType)
struct FObjectToolsetTestOuterStruct
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "ObjectToolsetTest")
	TArray<int32> InnerItems;
};

/** Minimal two-property object used by the ObjectToolset spec's scalar-property tests. */
UCLASS(MinimalAPI)
class UObjectToolsetTestObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadWrite, Category = "ObjectToolsetTest")
	float ANumber = 0.f;

	UPROPERTY(BlueprintReadWrite, Category = "ObjectToolsetTest")
	FString AString;
};

/** Object with array and nested-struct properties, used by the ObjectToolset spec's listing tests. */
UCLASS(MinimalAPI)
class UObjectToolsetTestContainerObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadWrite, Category = "ObjectToolsetTest")
	TArray<int32> IntArray;

	UPROPERTY(BlueprintReadWrite, Category = "ObjectToolsetTest")
	FObjectToolsetTestStruct StructProp;

	UPROPERTY(BlueprintReadWrite, Category = "ObjectToolsetTest")
	TArray<FObjectToolsetTestOuterStruct> OuterArray;
};
