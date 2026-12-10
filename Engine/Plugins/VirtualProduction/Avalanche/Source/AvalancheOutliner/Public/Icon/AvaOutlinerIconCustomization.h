// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class FAvaOutlinerItem;
struct FSlateIcon;

class IAvaOutlinerIconCustomization
{
public:
	virtual ~IAvaOutlinerIconCustomization() = default;

	virtual FName GetOutlinerItemIdentifier() const = 0;

	virtual bool HasOverrideIcon(TSharedPtr<const FAvaOutlinerItem> InOutlinerItem) const = 0;

	virtual FSlateIcon GetOverrideIcon(TSharedPtr<const FAvaOutlinerItem> InOutlinerItem) const = 0;
};
