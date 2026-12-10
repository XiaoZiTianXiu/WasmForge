// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "UObject/ObjectMacros.h"
#include "TestFieldPathNetSerializer.generated.h"

USTRUCT()
struct FSimpleStructForFieldPathNetSerializerTest
{
	GENERATED_BODY()

	UPROPERTY()
	uint32 PropertyToFind;
};

UCLASS()
class USimpleClassForFieldPathNetSerializerTest : public UObject
{
	GENERATED_BODY()

	UPROPERTY()
	int32 PropertyToFind;
};

USTRUCT()
struct FInheritedSimpleStructForFieldPathNetSerializerTest : public FSimpleStructForFieldPathNetSerializerTest
{
	GENERATED_BODY()

	UPROPERTY()
	bool bSomeOtherProperty;
};

UCLASS()
class UInheritedSimpleClassForFieldPathNetSerializerTest : public USimpleClassForFieldPathNetSerializerTest
{
	GENERATED_BODY()

	UPROPERTY()
	bool bSomeOtherProperty;
};

USTRUCT()
struct FDeepInheritedSimpleStructForFieldPathNetSerializerTest : public FInheritedSimpleStructForFieldPathNetSerializerTest
{
	GENERATED_BODY()
};

USTRUCT()
struct FNestedSimpleStructForFieldPathNetSerializerTest
{
	GENERATED_BODY()

	UPROPERTY()
	bool bSomeOtherProperty;

	UPROPERTY()
	FSimpleStructForFieldPathNetSerializerTest NestedStruct;

	UPROPERTY()
	FSimpleStructForFieldPathNetSerializerTest NestedStruct2;
};
