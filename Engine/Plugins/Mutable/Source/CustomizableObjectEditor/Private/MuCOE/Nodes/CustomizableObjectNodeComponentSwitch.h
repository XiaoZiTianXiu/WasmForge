// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CONodeSwitch.h"

#include "CustomizableObjectNodeComponentSwitch.generated.h"

#define UE_API CUSTOMIZABLEOBJECTEDITOR_API


// DEPRECATED
UCLASS(NotPlaceable, HideDropdown)
class UCustomizableObjectNodeComponentSwitch : public UCONodeSwitch
{
public:
	GENERATED_BODY()
	
	// UCustomizableObjectNodeSwitch interface
	virtual void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion) override;
};

#undef UE_API
