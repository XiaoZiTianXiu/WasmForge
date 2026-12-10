// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"

class FString;

namespace LocalizationDelegates
{

/**
 * Delegate called when any on-disk data for the given localization target is updated.
 */
LOCALIZATION_API extern TMulticastDelegate<void(const FString& LocalizationTargetPath)> OnLocalizationTargetDataUpdated;

}
