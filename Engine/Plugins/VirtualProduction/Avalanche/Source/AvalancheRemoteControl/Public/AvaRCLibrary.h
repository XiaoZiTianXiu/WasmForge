// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "AvaRCLibrary.generated.h"

class URCVirtualPropertyBase;

UCLASS()
class UAvaRCLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="Remote Control", meta=(WorldContext="InWorldContextObject"))
	static AVALANCHEREMOTECONTROL_API TArray<AActor*> GetControlledActors(UObject* InWorldContextObject, URCVirtualPropertyBase* InController);
};
