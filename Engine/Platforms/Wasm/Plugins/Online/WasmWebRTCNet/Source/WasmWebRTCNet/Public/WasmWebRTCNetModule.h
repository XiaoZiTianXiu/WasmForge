// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

#ifndef WASM_WEBRTC_SOCKETSUBSYSTEM
#define WASM_WEBRTC_SOCKETSUBSYSTEM FName(TEXT("WASM_WEBRTC"))
#endif

class FSocketSubsystemWebRTC;

/**
 * Module interface for WasmWebRTCNet.
 * Registers the "WASM_WEBRTC" ISocketSubsystem on startup and cleans it up on shutdown.
 */
class FWasmWebRTCNetModule : public IModuleInterface
{
public:
	WASMWEBRTCNET_API virtual void StartupModule() override;
	WASMWEBRTCNET_API virtual void ShutdownModule() override;

	virtual bool SupportsDynamicReloading() override
	{
		return false;
	}

private:
	FSocketSubsystemWebRTC* SocketSubsystem = nullptr;
};
