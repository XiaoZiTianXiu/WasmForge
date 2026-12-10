// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "UObject/NameTypes.h"

#include "MTFWireSafetyPythonHelpers.generated.h"

class UClass;

// Test-only bridge to UE::MTF::ValidateUFunctionWireSafety. Exists so Python / BP tests can verify the walker rejects wire-unsafe UFunctions on content-authored UClasses.
UCLASS()
class UMTFWireSafetyPythonHelpers : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "MTF|Tests|WireSafety")
	static bool ValidateClassFunctionWireSafety(UClass* Class, FName FunctionName);
};
