// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Features/IModularFeature.h"

/**
 * A modular feature a platform's editor module can register to tell the Platforms menu that the open project cannot use
 * the platform (for example a platform that needs a C++ project, opened with a content-only one). The menu then greys out
 * the platform's Cook, Package, custom build and Quick Launch entries and shows the reason as their tooltip. Header only:
 * a platform includes it and registers an implementation with IModularFeatures, without linking TurnkeySupport.
 */
class ITurnkeyPlatformAvailability : public IModularFeature
{
public:
	static FName GetModularFeatureName()
	{
		static const FName FeatureName(TEXT("TurnkeyPlatformAvailability"));
		return FeatureName;
	}

	/**
	 * Called while the menu is open (by its CanExecute and tooltip attributes), so it must be cheap.
	 *
	 * @param IniPlatformName The platform (its ini name, such as "Android")
	 * @param OutReason Why the project cannot use the platform, shown as the tooltip of its greyed-out entries
	 * @return false when the open project cannot use the platform
	 */
	virtual bool IsPlatformAvailableForProject(FName IniPlatformName, FText& OutReason) const = 0;

	virtual ~ITurnkeyPlatformAvailability() = default;
};
