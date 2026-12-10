// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma  once 

/*------------------------------------------------------------------------------------
IAndroidTargetPlatformSettingsModule interface
------------------------------------------------------------------------------------*/

#include "CoreMinimal.h"
#include "Interfaces/ITargetPlatformSettingsModule.h"
#include "AndroidTargetPlatformSettings.h"

class IAndroidTargetPlatformSettingsModule : public ITargetPlatformSettingsModule
{
public:
	virtual void GetSinglePlatformSettings(TMap<EAndroidTextureFormatCategory, ITargetPlatformSettings*>& OutMap) = 0;
	virtual ITargetPlatformSettings* GetMultiPlatformSettings() = 0;
	virtual ITargetPlatformSettings* GetXRPlatformSettings() = 0;
};
