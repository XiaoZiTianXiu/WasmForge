// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EdGraphUtilities.h"

class SGraphPin;
class UK2Node_CallFunction;

namespace UE::Cameras
{

/**
 * Graph editor pin factory for camera-specific pin widgets.
 */
struct FGameplayCamerasGraphPanelPinFactory : public FGraphPanelPinFactory
{
public:

	// FGraphPanelPinFactory interface.
	virtual TSharedPtr<SGraphPin> CreatePin(UEdGraphPin* Pin) const override;
};

}  // namespace UE::Cameras

