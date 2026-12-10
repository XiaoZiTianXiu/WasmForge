// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "LiveLinkXRConnectionSettings.generated.h"

USTRUCT()
struct LIVELINKXR_API FLiveLinkXRConnectionSettings
{
	GENERATED_BODY()

public:
	/** Track all tracker pucks */
	UPROPERTY(EditAnywhere, Category = "Connection Settings")
	bool bTrackTrackers = true;

	/** Track all controllers */
	UPROPERTY(EditAnywhere, Category = "Connection Settings")
	bool bTrackControllers = false;

	/** Track all HMDs */
	UPROPERTY(EditAnywhere, Category = "Connection Settings")
	bool bTrackHMDs = false;

	/** Update rate (in Hz) at which to read the tracking data for each device */
	UPROPERTY(EditAnywhere, Category = "Connection Settings", meta = (ClampMin = 1, ClampMax = 1000))
	uint32 LocalUpdateRateInHz = 60;
};
