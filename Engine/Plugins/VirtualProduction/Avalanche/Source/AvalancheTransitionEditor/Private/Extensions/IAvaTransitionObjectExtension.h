// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaType.h"

class UObject;
struct FPropertyChangedEvent;

/** Extension for a View Model that represents a UObject */
class IAvaTransitionObjectExtension
{
public:
	UE_AVA_TYPE(IAvaTransitionObjectExtension)

	virtual UObject* GetObject() const = 0;

	virtual void OnPropertiesChanged(const FPropertyChangedEvent& InPropertyChangedEvent) = 0;
};
