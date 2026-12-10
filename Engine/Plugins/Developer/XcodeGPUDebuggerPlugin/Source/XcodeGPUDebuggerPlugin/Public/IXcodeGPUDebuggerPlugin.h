// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IInputDeviceModule.h"
#include "IRenderCaptureProvider.h"

class IXcodeGPUDebuggerPlugin : public IInputDeviceModule, public IRenderCaptureProvider
{
public:
	static inline IXcodeGPUDebuggerPlugin& Get()
	{
		return FModuleManager::LoadModuleChecked<IXcodeGPUDebuggerPlugin>("XcodeGPUDebugger");
	}

	static inline bool IsAvailable()
	{
		return FModuleManager::Get().IsModuleLoaded("XcodeGPUDebugger");
	}
};
