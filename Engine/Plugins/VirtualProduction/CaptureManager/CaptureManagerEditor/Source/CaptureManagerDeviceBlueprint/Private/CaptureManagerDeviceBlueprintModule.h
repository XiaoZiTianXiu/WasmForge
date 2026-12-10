// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/CriticalSection.h"
#include "Misc/Optional.h"
#include "Modules/ModuleInterface.h"
#include "ToolsetCore/ToolsetRegistration.h"
#include "CaptureManagerDeviceSession.h"
#include "UObject/StrongObjectPtr.h"

class FCaptureManagerDeviceBlueprintModule : public IModuleInterface
{
public:
	void StartupModule() override;
	void ShutdownModule() override;

	void RegisterSession(UCaptureManagerDeviceSession* Session);
	void UnregisterSession(UCaptureManagerDeviceSession* Session);

private:
	FCriticalSection SessionsMutex;
	TArray<TStrongObjectPtr<UCaptureManagerDeviceSession>> ActiveSessions;

	/** Expose the AICallable functions over MCP while a toolset registrar is loaded. */
	TOptional<UE::Toolset::FToolsetRegistration> ToolsetRegistration;
};
