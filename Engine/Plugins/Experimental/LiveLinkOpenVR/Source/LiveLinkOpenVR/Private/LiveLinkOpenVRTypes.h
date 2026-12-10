// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LiveLinkSourceSettings.h"
#include "LiveLinkOpenVRTypes.generated.h"


/** Settings relevant to both initial factory/"connection" as well as existing sources. */
USTRUCT()
struct FLiveLinkOpenVRCommonSettings
{
	GENERATED_BODY()

public:
	/** Update rate (in Hz) at which to read the tracking data for each device */
	UPROPERTY(EditAnywhere, Category="LiveLinkOpenVR Settings", meta=(ClampMin=1, ClampMax=1000))
	uint32 LocalUpdateRateInHz = 60;
};


USTRUCT()
struct FLiveLinkOpenVRConnectionSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="LiveLinkOpenVR Settings", meta=(ShowOnlyInnerProperties))
	FLiveLinkOpenVRCommonSettings CommonSettings;

	/** Track all tracker pucks */
	UPROPERTY(EditAnywhere, Category="LiveLinkOpenVR Settings")
	bool bTrackTrackers = true;

	/** Track all tracking references (e.g. base stations) */
	UPROPERTY(EditAnywhere, Category="LiveLinkOpenVR Settings")
	bool bTrackTrackingReferences = true;

	/** Track all controllers */
	UPROPERTY(EditAnywhere, Category="LiveLinkOpenVR Settings")
	bool bTrackControllers = false;

	/** Track all HMDs */
	UPROPERTY(EditAnywhere, Category="LiveLinkOpenVR Settings")
	bool bTrackHMDs = false;
};


UCLASS()
class ULiveLinkOpenVRSourceSettings : public ULiveLinkSourceSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category="LiveLinkOpenVR Settings", meta=(ShowOnlyInnerProperties))
	FLiveLinkOpenVRCommonSettings CommonSettings;
};
