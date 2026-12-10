// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IInputDeviceModule.h"

/**
 * Input Device module that will create the Game Input Device to handle input on Windows platforms.
 */
class FGameInputWindowsModule : public IInputDeviceModule
{
public:
	static FGameInputWindowsModule& Get();

	/** Returns true if this module is loaded (aka available) by the FModuleManager */
	static bool IsAvailable();

	//~ Begin IInputDeviceModule interface
	virtual TSharedPtr<IInputDevice> CreateInputDevice(const TSharedRef<FGenericApplicationMessageHandler>& InMessageHandler) override;
	virtual const TCHAR* GetPreferredDeviceAPIString() const override;
	//~ End IInputDeviceModule interface
};