// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "AvaTransitionCameraLibrary.generated.h"

UCLASS()
class UAvaTransitionCameraLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="Transition Logic|Camera", meta=(DefaultToSelf="InTransitionNode"))
	static bool ConditionallyUpdateViewTarget(UObject* InTransitionNode);
};
