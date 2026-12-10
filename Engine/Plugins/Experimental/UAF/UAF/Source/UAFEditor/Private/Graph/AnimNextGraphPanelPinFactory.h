// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "EdGraphUtilities.h"

#define UE_API UAFEDITOR_API

class FAnimNextGraphPanelPinFactoryEditor : public FGraphPanelPinFactory
{
public:
	// FGraphPanelPinFactory interface
	UE_API virtual TSharedPtr<SGraphPin> CreatePin(UEdGraphPin* InPin) const override;
};

#undef UE_API
