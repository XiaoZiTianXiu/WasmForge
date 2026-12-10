// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "GuidConverterTest.generated.h"


UCLASS(BlueprintType)
class UGuidConverterTestObject : public UObject
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category="GuidConverterTest")
	void TestGuidParam(FGuid TestGuid) {}

	UFUNCTION(BlueprintCallable, Category="GuidConverterTest")
	void TestDefault(FGuid TestGuid = FGuid()) {}
};

/** A typed id: a struct derived from FGuid that adds nothing to it */
USTRUCT()
struct FGuidConverterTestTypedId : public FGuid
{
	GENERATED_BODY()
};

/** A struct derived from FGuid that adds a member of its own */
USTRUCT()
struct FGuidConverterTestExtendedGuid : public FGuid
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Extra = 0;
};

USTRUCT(BlueprintType)
struct FGuidConverterTest
{
	GENERATED_BODY()
public:
	UPROPERTY()
	FGuid TestGuid;

	/**
	 * TestDocumentedGuidDesc
	 */
	UPROPERTY()
	FGuid TestDocumentedGuid;

	UPROPERTY()
	FGuidConverterTestTypedId TestTypedId;

	UPROPERTY()
	FGuidConverterTestExtendedGuid TestExtendedGuid;
};
