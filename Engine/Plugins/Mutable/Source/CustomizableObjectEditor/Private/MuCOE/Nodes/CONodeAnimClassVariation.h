// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCOE/Nodes/CustomizableObjectNodeVariation.h"

#include "CONodeAnimClassVariation.generated.h"


/** Selects an Anim Class variation based on active tags. */
UCLASS()
class UCONodeAnimClassVariation : public UCustomizableObjectNodeVariation
{
public:
	GENERATED_BODY()

	// UCustomizableObjectNode interface
	virtual void BackwardsCompatibleFixup(int32 CustomizableObjectCustomVersion) override;

	// UCustomizableObjectNodeVariation interface
	virtual FName GetCategory() const override;
};
