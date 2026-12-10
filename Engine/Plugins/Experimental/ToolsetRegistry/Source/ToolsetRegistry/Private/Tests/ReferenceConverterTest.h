// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SubclassOf.h"
#include "UObject/Interface.h"

#include "ReferenceConverterTest.generated.h"


UCLASS(BlueprintType)
class UReferenceConverterTestObject : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(Instanced)
	TObjectPtr<UReferenceConverterTestObject> TestInstancedObject;

	UPROPERTY(Instanced)
	TArray<TObjectPtr<UReferenceConverterTestObject>> TestInstancedArray;

	/// Plain field used to verify inline properties are applied when creating an instanced sub-object.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ReferenceConverterTest")
	int32 TestValue = 0;

	UPROPERTY(meta = (ObjectMustImplement = "/Script/ToolsetRegistry.ReferenceConverterTestInterface"))
	TObjectPtr<UObject> TestInterfaceObject;

	UPROPERTY(Instanced, meta = (ObjectMustImplement = "/Script/ToolsetRegistry.ReferenceConverterTestInterface"))
	TObjectPtr<UObject> TestInstancedInterfaceObject;

	UPROPERTY(meta = (ObjectMustImplement = "/Script/ToolsetRegistry.ReferenceConverterTestInterface"))
	TArray<TObjectPtr<UObject>> TestInterfaceArray;

	UPROPERTY(meta = (ObjectMustImplement = "/Script/ToolsetRegistry.ReferenceConverterTestInterface"))
	TMap<TObjectPtr<UReferenceConverterTestObject>, TObjectPtr<UObject>> TestInterfaceMap;

	UFUNCTION(BlueprintCallable, Category="ReferenceConverterTest")
	void TestOptionalObject(UObject* TestObject = nullptr) {}

	UFUNCTION(BlueprintCallable, Category="ReferenceConverterTest")
	void TestObjectParam(UObject* TestObject) {}

	UFUNCTION(BlueprintCallable, Category="ReferenceConverterTest")
	void TestSpecObjectParam(UReferenceConverterTestObject* TestObject) {}

	UFUNCTION(BlueprintCallable, Category="ReferenceConverterTest")
	void TestClassParam(UClass* TestClass) {}

	UFUNCTION(BlueprintCallable, Category="ReferenceConverterTest")
	void TestSubClassParam(TSubclassOf<UReferenceConverterTestObject> TestClass) {}

	UFUNCTION(BlueprintCallable, Category="ReferenceConverterTest")
	void TestSoftObjectParam(TSoftObjectPtr<UReferenceConverterTestObject> TestObject) {}

	UFUNCTION(BlueprintCallable, Category="ReferenceConverterTest")
	void TestSoftClassParam(TSoftClassPtr<UReferenceConverterTestObject> TestClass) {}

	UFUNCTION(BlueprintCallable, Category="ReferenceConverterTest")
	void TestSoftObjectPathParam(FSoftObjectPath TestObjectPath) {}

	UFUNCTION(BlueprintCallable, Category="ReferenceConverterTest")
	void TestSoftClassPathParam(FSoftClassPath TestClassPath) {}

	UFUNCTION(BlueprintCallable, Category="ReferenceConverterTest")
	void TestDefault(UObject* TestObject = nullptr) {}
};

UINTERFACE()
class UReferenceConverterTestInterface : public UInterface
{
	GENERATED_BODY()
};

class IReferenceConverterTestInterface
{
	GENERATED_BODY()
};

UCLASS()
class UReferenceConverterTestInterfaceObject : public UObject, public IReferenceConverterTestInterface
{
	GENERATED_BODY()
};

USTRUCT(BlueprintType)
struct FReferenceConverterTest
{
	GENERATED_BODY()
public:
	UPROPERTY()
	TObjectPtr<UReferenceConverterTestObject> TestObject;

	/**
	 * TestDocumentedObjectDesc
	 */
	UPROPERTY()
	TObjectPtr<UReferenceConverterTestObject> TestDocumentedObject;

	UPROPERTY()
	FSoftObjectPath TestObjectPath;

	UPROPERTY()
	TSoftObjectPtr<UReferenceConverterTestObject> TestObjectSoft;

	UPROPERTY()
	TWeakObjectPtr<UReferenceConverterTestObject> TestObjectWeak;

	UPROPERTY()
	TSubclassOf<UReferenceConverterTestObject> TestClass;

	UPROPERTY()
	FSoftClassPath TestClassPath;
};
