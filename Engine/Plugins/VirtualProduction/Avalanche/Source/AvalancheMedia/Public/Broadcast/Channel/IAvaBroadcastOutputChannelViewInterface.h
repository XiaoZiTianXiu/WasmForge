// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "IAvaBroadcastOutputChannelViewInterface.generated.h"

UINTERFACE(MinimalAPI, Blueprintable)
class UAvaBroadcastOutputChannelViewInterface : public UInterface
{
	GENERATED_BODY()
};

class IAvaBroadcastOutputChannelViewInterface
{
	GENERATED_BODY()
	
public:
	
	UFUNCTION(BlueprintNativeEvent, Category = "Motion Design Output Channel")
	void SetChannelName(const FText& InChannelName);
};
