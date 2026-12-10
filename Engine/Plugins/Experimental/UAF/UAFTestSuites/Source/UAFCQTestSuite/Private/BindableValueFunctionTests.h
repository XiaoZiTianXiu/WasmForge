// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "AnimNextFunctionReference.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Containers/UnrealString.h"
#include "UObject/Object.h"

#include "BindableValueFunctionTests.generated.h"

// A function input that owns memory, so passing it by copying its bytes would be wrong.
USTRUCT()
struct FUAFBindableArgumentTestStruct
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Test")
	FString Text;

	UPROPERTY(EditAnywhere, Category = "Test")
	int32 Number = 0;
};

// The layout FUAFPropertyBinding had before its function reference became an FUAFFunctionCall.
USTRUCT(meta = (Hidden))
struct FUAFLegacyFunctionBindingTestStruct
{
	GENERATED_BODY()

	UPROPERTY()
	FAnimNextFunctionReference SourceFunction;

	UPROPERTY()
	EUAFBindingSourceType SourceType = EUAFBindingSourceType::Variable;
};

// An object holding one bindable, so a details panel can edit it for several objects at once.
UCLASS()
class UUAFBindableFunctionTestObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Test")
	FBindableInt32 Value;
};
