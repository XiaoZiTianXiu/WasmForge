// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "ZiplineInterface.generated.h"



UINTERFACE(MinimalAPI)
class UZipline : public UInterface
{
	GENERATED_BODY()
};


/** Interface that can be implemented on an object supporting simple zipline traversal between 2 points, 
    represented as Scene Components. */
class IZipline
{
	GENERATED_BODY()
public:

	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Zipline")
	USceneComponent* GetStartComponent();

	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "Zipline")
	USceneComponent* GetEndComponent();
};
