// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaTransitionViewModelRegistryKey.h"
#include "Misc/Guid.h"

template<>
struct TAvaTransitionViewModelRegistryKey<FGuid>
{
	static constexpr int32 Id = 2;

	static bool IsValid(const FGuid& InKey);

	static bool TryGetKey(const TSharedRef<FAvaTransitionViewModel>& InViewModel, FGuid& OutKey);
};
