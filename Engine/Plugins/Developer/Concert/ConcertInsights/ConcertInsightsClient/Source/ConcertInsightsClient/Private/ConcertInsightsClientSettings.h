// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "ConcertInsightsClientSettings.generated.h"

UCLASS(config = EditorPerProjectUserSettings)
class CONCERTINSIGHTSCLIENT_API UConcertInsightsClientSettings : public UObject
{
	GENERATED_BODY()
public:

	static UConcertInsightsClientSettings* Get() { return GetMutableDefault<UConcertInsightsClientSettings>(); }

	/** This is the IP address that is sent to all endpoints to trace to when starting a synchronized trace. */
	UPROPERTY(config)
	FString SynchronizedTraceDestinationIP = TEXT("localhost");
};
