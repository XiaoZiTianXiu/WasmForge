// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "IVPContextMenuProvider.generated.h"


class UVPContextMenu;

UINTERFACE(BlueprintType)
class UVPContextMenuProvider : public UInterface
{
	GENERATED_BODY()
};


class IVPContextMenuProvider : public IInterface
{
	GENERATED_BODY()

public:
	UE_DEPRECATED(5.5,"Code will be removed from UE5.7")
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, CallInEditor, Category = "Virtual Production", meta=(DeprecatedFunction, DeprecationMessage="This function will be removed from UE5.7"))
	void OnCreateContextMenu();
};
