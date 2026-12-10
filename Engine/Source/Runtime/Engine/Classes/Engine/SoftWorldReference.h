// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "SoftWorldReference.generated.h"

class UWorld;

/** A simple wrapper type to enable content-defined structs to hold soft references to UWorld assets **/
USTRUCT(BlueprintType)
struct FSoftWorldReference
{
	GENERATED_BODY();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Asset")
	TSoftObjectPtr<UWorld> WorldAsset;
};
