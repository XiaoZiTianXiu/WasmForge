// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MSGameStorePlatformFeatures.h"
#if WITH_GRDK
#include "Microsoft/AllowMicrosoftPlatformTypes.h"
#include <XGame.h>
#include <XAppCapture.h>
#include "Microsoft/HideMicrosoftPlatformTypes.h"

void FMSGameStorePlatformFeaturesModule::SetScreenshotEnableState(bool bEnabled)
{
	if (bEnabled)
	{
		XAppCaptureEnableRecord();
	}
	else
	{
		XAppCaptureDisableRecord();
	}
}


FString FMSGameStorePlatformFeaturesModule::GetUniqueAppId()
{
	uint32_t TitleId = 0;
	if (SUCCEEDED(XGameGetXboxTitleId(&TitleId)))
	{
		return FString::Printf(TEXT("%X"), TitleId);
	}
	else
	{
		return FString();
	}
}
#endif //WITH_GRDK

IMPLEMENT_MODULE(FMSGameStorePlatformFeaturesModule, MSGameStorePlatformFeatures);
