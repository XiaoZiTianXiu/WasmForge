// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WindowsPlatformFeatures.h"

class FMSGameStorePlatformFeaturesModule : public FWindowsPlatformFeaturesModule
{
public:
#if WITH_GRDK
	virtual FString GetUniqueAppId() override;
	virtual void SetScreenshotEnableState(bool bEnabled) override;
#endif
};

