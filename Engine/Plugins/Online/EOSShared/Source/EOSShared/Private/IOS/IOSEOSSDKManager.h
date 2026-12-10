// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EOS_SDK

#include "EOSSDKManager.h"

class FIOSEOSSDKManager : public FEOSSDKManager
{
public:
	FIOSEOSSDKManager();
	~FIOSEOSSDKManager();

	virtual FString GetCacheDirBase() const override;
private:
	void OnApplicationForegroundChanged(bool bWillBeOnBackground);
};

using FPlatformEOSSDKManager = FIOSEOSSDKManager;

#endif // WITH_EOS_SDK
