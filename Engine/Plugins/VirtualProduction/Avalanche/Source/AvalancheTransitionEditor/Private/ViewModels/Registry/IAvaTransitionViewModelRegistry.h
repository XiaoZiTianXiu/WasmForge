// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointerFwd.h"

class FAvaTransitionViewModel;

/**
 * Interface to allow View Models to be registered via some common interface or trait
 * @see TAvaTransitionViewModelRegistry, TAvaTransitionViewModelRegistryKey
 */
struct IAvaTransitionViewModelRegistry
{
	virtual ~IAvaTransitionViewModelRegistry() = default;

	virtual void RegisterViewModel(const TSharedRef<FAvaTransitionViewModel>& InViewModel) = 0;

	virtual void Refresh() = 0;
};
