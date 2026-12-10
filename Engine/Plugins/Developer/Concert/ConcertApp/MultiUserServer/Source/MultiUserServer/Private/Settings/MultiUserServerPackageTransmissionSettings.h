// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ConcertFrontendUtils.h"
#include "MultiUserServerPackageTransmissionSettings.generated.h"

/**
 * 
 */
UCLASS(config = MultiUserServerUserSettings, DefaultConfig)
class MULTIUSERSERVER_API UMultiUserServerPackageTransmissionSettings : public UObject
{
	GENERATED_BODY()
public:

	static UMultiUserServerPackageTransmissionSettings* GetSettings();

	/** How to display FPackageTransmissionEntry::Time */
	UPROPERTY(Config)
	ETimeFormat TimestampTimeFormat = ETimeFormat::Absolute;
};
