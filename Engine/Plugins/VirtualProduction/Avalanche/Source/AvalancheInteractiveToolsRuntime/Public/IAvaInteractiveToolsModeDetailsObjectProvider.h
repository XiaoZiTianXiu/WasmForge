// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "IAvaInteractiveToolsModeDetailsObjectProvider.generated.h"

class UObject;

UINTERFACE(MinimalAPI)
class UAvaInteractiveToolsModeDetailsObjectProvider : public UInterface
{
	GENERATED_BODY()
};

class AVALANCHEINTERACTIVETOOLSRUNTIME_API IAvaInteractiveToolsModeDetailsObjectProvider
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintNativeEvent, CallInEditor, Category = "Motion Design Interactive Tools")
	UObject* GetModeDetailsObject() const;

	virtual UObject* GetModeDetailsObject_Implementation() const PURE_VIRTUAL(IAvaInteractiveToolsModeDetailsObjectProvider::GetModeDetailsObject, return nullptr;)
};
