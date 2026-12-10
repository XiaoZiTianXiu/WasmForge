// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"

#include "PropertyAccessorsTest.generated.h"

UCLASS(BlueprintType, MinimalAPI, Hidden)
class UToolsetRegistryPropertyAccessorsTestObject : public UObject
{
	GENERATED_BODY()
};

// Distinct UObject subclass used by the "wrong-cast-type" negative test. Only exists so
// FToolsetRegistryPropertyValueAsObjectTestStruct can hold a field whose static type differs
// from UToolsetRegistryPropertyAccessorsTestObject; keeps the test Engine-free.
UCLASS(MinimalAPI, Hidden)
class UToolsetRegistryPropertyAccessorsOtherTestObject : public UObject
{
	GENERATED_BODY()
};

USTRUCT(BlueprintType)
struct FToolsetRegistryPropertyValueAsObjectTestStruct
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TObjectPtr<UToolsetRegistryPropertyAccessorsTestObject> TestObject;

	UPROPERTY()
	TObjectPtr<UToolsetRegistryPropertyAccessorsOtherTestObject> TestOtherObject;

	UPROPERTY()
	int TestInt = 0;

public:
	static FProperty* FindPropertyByName(
		FAutomationTestBase& Test, const FString& PropertyName)
	{
		FProperty* Property = StaticStruct()->FindPropertyByName(*PropertyName);
		if (!Test.TestTrue(
				FString::Printf(TEXT("Has %s"), *PropertyName),
				Property != nullptr))
		{
			return nullptr;
		}
		return Property;
	}

	static FProperty* FindTestObjectProperty(FAutomationTestBase& Test)
	{
		return FindPropertyByName(Test, TEXT("TestObject"));
	}

	static FProperty* FindTestOtherObjectProperty(FAutomationTestBase& Test)
	{
		return FindPropertyByName(Test, TEXT("TestOtherObject"));
	}

	static FProperty* FindIntProperty(FAutomationTestBase& Test)
	{
		return FindPropertyByName(Test, TEXT("TestInt"));
	}
};
