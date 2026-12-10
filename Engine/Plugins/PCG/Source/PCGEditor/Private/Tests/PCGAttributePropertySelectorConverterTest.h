// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Metadata/PCGAttributePropertySelector.h"

#include "PCGAttributePropertySelectorConverterTest.generated.h"

// Test-only USTRUCT used to surface a real FProperty for the selector to the converter.
USTRUCT()
struct FPCGAttributeSelectorTestHolder
{
	GENERATED_BODY()

	UPROPERTY()
	FPCGAttributePropertyInputSelector Selector;

	UPROPERTY()
	FString PlainString;
};
