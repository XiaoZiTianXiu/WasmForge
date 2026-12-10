// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaType.h"

struct FGuid;

/** Extension for a View Model that can be handles an underlying Guid */
class IAvaTransitionGuidExtension
{
public:
	UE_AVA_TYPE(IAvaTransitionGuidExtension)

	virtual const FGuid& GetGuid() const = 0;
};
