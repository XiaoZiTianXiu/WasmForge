// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaType.h"
#include "Templates/SharedPointerFwd.h"

class SWidget;

/** Extension for a View Model that can supports creating its own widget */
class IAvaTransitionWidgetExtension
{
public:
	UE_AVA_TYPE(IAvaTransitionWidgetExtension)

	virtual TSharedRef<SWidget> CreateWidget() = 0;
};
