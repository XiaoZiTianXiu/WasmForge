// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IInputDeviceModule.h"

/**
 * Input Device Module for XInput, an input API for Windows.
 */
class FXInputDeviceModule final : public IInputDeviceModule
{
public:
	//~ Begin IInputDeviceModule interface
	virtual TSharedPtr<IInputDevice> CreateInputDevice(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler) override;
	virtual TSharedPtr<IInputDevice> CreateInputDevice(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler, FInputDeviceCreationParameters InParameters) override;
	virtual const TCHAR* GetPreferredDeviceAPIString() const override;
	//~ End IInputDeviceModule interface
};
