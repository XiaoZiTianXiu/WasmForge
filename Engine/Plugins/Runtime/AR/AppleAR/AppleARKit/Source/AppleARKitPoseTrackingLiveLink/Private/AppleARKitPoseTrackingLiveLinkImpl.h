// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AppleARKitPoseTrackingLiveLink.h"
#include "AppleARKitPoseTrackingLiveLinkSourceFactory.h"
#include "AppleARKitConversion.h"


class APPLEARKITPOSETRACKINGLIVELINK_API FAppleARKitPoseTrackingLiveLink :
	public IAppleARKitPoseTrackingLiveLink,
	public TSharedFromThis<FAppleARKitPoseTrackingLiveLink, ESPMode::ThreadSafe>
{
public:
	FAppleARKitPoseTrackingLiveLink();
	virtual ~FAppleARKitPoseTrackingLiveLink();

	void Init();
	void Shutdown();

private:
#if SUPPORTS_ARKIT_3_0
	// ~IAppleARKitPoseTrackingLiveLink
	void PublishLiveLinkData(TSharedPtr<FAppleARKitAnchorData> Anchor) override;
	// ~IAppleARKitPoseTrackingLiveLink

#endif

	// ~IAppleARKitPoseTrackingLiveLink
	const TArray<FTransform>* GetRefPoseTransforms() const override;
	// ~IAppleARKitPoseTrackingLiveLink	

	/** If requested, publishes face ar updates to LiveLink for the animation system to use */
	TSharedPtr<ILiveLinkSourceARKitPoseTracking> LiveLinkSource;
	/** Copied from the UARSessionConfig project settings object */
	FName PoseTrackingLiveLinkSubjectName;
	/** The id of this device */
	FName LocalDeviceId;
};

