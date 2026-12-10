// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConcertFrontendUtils.h"
#include "ConcertTransportLogSettings.generated.h"

/**
 * 
 */
UCLASS(config = MultiUserServerUserSettings, DefaultConfig)
class MULTIUSERSERVER_API UConcertTransportLogSettings : public UObject
{
	GENERATED_BODY()
public:

	static UConcertTransportLogSettings* GetSettings();

	/** How to displayed FConcertLog::Timestamp */
	UPROPERTY(Config)
	ETimeFormat TimestampTimeFormat = ETimeFormat::Absolute;
};
