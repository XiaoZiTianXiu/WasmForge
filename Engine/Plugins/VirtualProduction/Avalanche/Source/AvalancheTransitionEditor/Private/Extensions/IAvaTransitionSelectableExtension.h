// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaType.h"

/** Extension for a View Model that supports being selected */
class IAvaTransitionSelectableExtension
{
public:
	UE_AVA_TYPE(IAvaTransitionSelectableExtension)

	virtual void SetSelected(bool bInIsSelected) = 0;

	virtual bool IsSelected() const = 0;
};
