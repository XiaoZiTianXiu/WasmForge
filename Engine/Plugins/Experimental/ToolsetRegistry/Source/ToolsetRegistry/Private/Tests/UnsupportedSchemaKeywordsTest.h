// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Dom/JsonObject.h"
#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"

#include "AsyncFunctionResult/AsyncFunctionResultJson.h"

#include "UnsupportedSchemaKeywordsTest.generated.h"

// Async result whose value schema is written to stand on its own: it names itself with "$id" and
// points at "#/definitions/Node" from several subschema positions, none of which resolve once nested
// under outputSchema. It also carries "$ref" as a property name and inside a "default" value.
UCLASS(Hidden)
class UUnsupportedSchemaKeywordsTestResult : public UAsyncFunctionResultJson
{
	GENERATED_BODY()

public:
	virtual TSharedRef<FJsonObject> MakeJsonSchema() const override;
};

// Async result whose value schema carries a "$comment", the only $-keyword tool schemas allow.
UCLASS(Hidden)
class UCommentedSchemaTestResult : public UAsyncFunctionResultJson
{
	GENERATED_BODY()

public:
	virtual TSharedRef<FJsonObject> MakeJsonSchema() const override;
};

USTRUCT(BlueprintType)
struct FUnsupportedSchemaKeywordsTestInnerStruct
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Test")
	int32 Definitions = 0;
};

// Member names that match keywords ("definitions", "id"), directly and one struct down.
USTRUCT(BlueprintType)
struct FUnsupportedSchemaKeywordsTestStruct
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Test")
	int32 Definitions = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Test")
	int32 Id = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Test")
	FUnsupportedSchemaKeywordsTestInnerStruct Inner;
};

UCLASS(Hidden)
class UUnsupportedSchemaKeywordsTestObject : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	static UUnsupportedSchemaKeywordsTestResult* GetTree()
	{
		return nullptr;
	}

	UFUNCTION()
	static UCommentedSchemaTestResult* GetCommented()
	{
		return nullptr;
	}

	// The parameter's schema name collides with the "definitions" keyword, but it is a property name.
	UFUNCTION()
	static void SetDefinitions(int32 Definitions)
	{
	}

	UFUNCTION()
	static void SetStruct(const FUnsupportedSchemaKeywordsTestStruct& Value)
	{
	}
};
