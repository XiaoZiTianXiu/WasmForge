// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Features/IModularFeature.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SubclassOf.h"

class UAssetUserData;

class ISubtitlesAndClosedCaptionsModule : public IModuleInterface, public IModularFeature
{
public:
	static FName GetModularFeatureName()
	{
		static const FName FeatureName = FName("SubtitlesAndClosedCaptions");
		return FeatureName;
	}

	virtual TSubclassOf<UAssetUserData> GetAssetUserDataClass() const = 0;
};
