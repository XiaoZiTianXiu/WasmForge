// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "StructUtils/InstancedStruct.h"

#include "MTFInvokeArgs.generated.h"

class UScriptStruct;

// Text round-trip wrappers so BP/Verse/Python can build FInstancedStruct without CustomThunk gates.
UCLASS(MinimalAPI)
class UMTFInvokeArgs : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	static MODULARTESTFRAMEWORK_API FInstancedStruct MakeInstancedStructFromText(UScriptStruct* ScriptStruct, const FString& Text);

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	static MODULARTESTFRAMEWORK_API FString InstancedStructToText(const FInstancedStruct& Value);
};

// Predicate-return contract for Env::TickUntilByName: BP/Verse/Python ops that drive eval-over-time waits return this struct so the framework can unmarshal a bool without a named-property convention.
USTRUCT(BlueprintType)
struct FMTFBoolResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "MTF|E2E")
	bool bValue = false;
};
