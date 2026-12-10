// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NavigationToolDefines.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

struct FSlateIcon;

namespace UE::SequenceNavigator
{

class FNavigationToolItem;

class INavigationToolIconCustomization
{
public:
	virtual ~INavigationToolIconCustomization() = default;

	virtual FName GetToolItemIdentifier() const = 0;

	virtual bool HasOverrideIcon(const FNavigationToolViewModelPtr& InItem) const = 0;

	virtual FSlateIcon GetOverrideIcon(const FNavigationToolViewModelPtr& InItem) const = 0;
};

} // namespace UE::SequenceNavigator
