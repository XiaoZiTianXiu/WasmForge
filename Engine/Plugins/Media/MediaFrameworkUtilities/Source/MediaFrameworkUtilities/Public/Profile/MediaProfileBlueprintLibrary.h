// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "MediaProfileBlueprintLibrary.generated.h"

class UMediaProfile;
class UProxyMediaOutput;
class UProxyMediaSource;

UCLASS(meta=(ScriptName="MediaProfileLibrary"))
class MEDIAFRAMEWORKUTILITIES_API UMediaProfileBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "MediaProfile")
	static UMediaProfile* GetMediaProfile();

	UFUNCTION(BlueprintCallable, Category = "MediaProfile")
	static void SetMediaProfile(UMediaProfile* MediaProfile);

	UFUNCTION(BlueprintCallable, Category = "MediaProfile")
	static TArray<UProxyMediaSource*> GetAllMediaSourceProxy();

	UFUNCTION(BlueprintCallable, Category = "MediaProfile")
	static TArray<UProxyMediaOutput*> GetAllMediaOutputProxy();
};
