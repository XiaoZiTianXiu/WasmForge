// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "IAvaRemoteControlInterface.generated.h"

/**
 * Interface for runtime remote control events.
 */
UINTERFACE(MinimalAPI, Blueprintable, meta=(DisplayName="Motion Design Remote Control Interface"))
class UAvaRemoteControlInterface : public UInterface
{
	GENERATED_BODY()
};

class IAvaRemoteControlInterface
{
	GENERATED_BODY()

public:
	/**
	 * Called when the remote control values are applied.
	 */
	UFUNCTION(BlueprintNativeEvent, Category = "Remote Control")
	AVALANCHEREMOTECONTROL_API void OnValuesApplied();

	virtual void OnValuesApplied_Implementation() {}
};
