// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "MQTTShared.h"

#include "MQTTClientSettings.generated.h"

/**
* MQTT Client Settings
*/
UCLASS(Config = MQTT)
class MQTTCORE_API UMQTTClientSettings final : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Config, Category = "Connection")
	FMQTTURL DefaultURL;

	/** Maximum messages to publish per second. */
	UPROPERTY(EditAnywhere, Config, Category = "Bandwidth")
	uint32 PublishRate = 60;
};
