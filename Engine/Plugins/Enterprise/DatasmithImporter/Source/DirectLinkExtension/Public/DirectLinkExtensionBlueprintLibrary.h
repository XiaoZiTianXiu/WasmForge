// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "DirectLinkExtensionBlueprintLibrary.generated.h"

UCLASS(MinimalAPI, meta = (ScriptName = "DirectLinkExtensionLibrary"))
class UDirectLinkExtensionBlueprintLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | DirectLink")
	static TArray<FString> GetAvailableDirectLinkSourcesUri();

	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | DirectLink")
	static bool ParseDirectLinkSourceUri(const FString& SourceUriString, FString& OutComputerName, FString& OutEndpointName, FString& OutExecutableName, FString& OutSourceName);
};