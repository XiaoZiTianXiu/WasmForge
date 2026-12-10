// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Interfaces/IAdvertisingProvider.h"

class FIOSAdvertisingProvider : public IAdvertisingProvider
{
public:
    //empty functions for now, this is Android-only support until iAd is replaced by AdMob
    virtual void ShowAdBanner( bool bShowOnBottomOfScreen, int32 AdID ) override {}
    virtual void HideAdBanner() override {}
    virtual void CloseAdBanner() override {}
    virtual int32 GetAdIDCount() override { return -1; }
    virtual void LoadInterstitialAd(int32 adID) override {}
	virtual bool IsInterstitialAdAvailable() override { return false; }
	virtual bool IsInterstitialAdRequested() override { return false; }
	virtual void ShowInterstitialAd() override {}
};
