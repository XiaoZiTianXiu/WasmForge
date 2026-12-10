// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "LiveLinkDebuggerBlueprintLibrary.generated.h"

UCLASS()
class ULiveLinkDebuggerBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

	UFUNCTION(BlueprintCallable, Category = "LiveLinkDebug")
	static void DisplayLiveLinkDebugger(FString SubjectName);

	UFUNCTION(BlueprintCallable, Category = "LiveLinkDebug")
	static void HideLiveLinkDebugger();
};