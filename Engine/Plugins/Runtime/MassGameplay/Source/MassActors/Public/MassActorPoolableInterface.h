// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "MassActorPoolableInterface.generated.h"

#define UE_API MASSACTORS_API

UINTERFACE(MinimalAPI, Blueprintable)
class UMassActorPoolableInterface : public UInterface
{
	GENERATED_UINTERFACE_BODY()
};

class IMassActorPoolableInterface : public IInterface
{
	GENERATED_IINTERFACE_BODY()

public:

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Mass|Actor Pooling")
	UE_API bool CanBePooled();

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Mass|Actor Pooling")
	UE_API void PrepareForPooling();

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Mass|Actor Pooling")
	UE_API void PrepareForGame();
};

#undef UE_API
