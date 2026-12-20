// Copyright Epic Games, Inc. All Rights Reserved.

#include "WasmWebRTCNetModule.h"
#include "WasmWebRTCNetLog.h"
#include "SocketSubsystemWebRTC.h"

#include "Modules/ModuleManager.h"
#include "SocketSubsystemModule.h"

DEFINE_LOG_CATEGORY(LogWasmWebRTCNet);

IMPLEMENT_MODULE(FWasmWebRTCNetModule, WasmWebRTCNet);

void FWasmWebRTCNetModule::StartupModule()
{
	if (SocketSubsystem != nullptr)
	{
		return;
	}

	FSocketSubsystemWebRTC* NewSubsystem = new FSocketSubsystemWebRTC();
	FString Error;
	if (!NewSubsystem->Init(Error))
	{
		UE_LOG(LogWasmWebRTCNet, Warning, TEXT("Failed to initialize FSocketSubsystemWebRTC: %s"), *Error);
		delete NewSubsystem;
		return;
	}

	FSocketSubsystemModule& SocketSubsystemModule = FModuleManager::LoadModuleChecked<FSocketSubsystemModule>(TEXT("Sockets"));
	SocketSubsystemModule.RegisterSocketSubsystem(WASM_WEBRTC_SOCKETSUBSYSTEM, NewSubsystem, false);
	SocketSubsystem = NewSubsystem;

	UE_LOG(LogWasmWebRTCNet, Log, TEXT("Registered Wasm WebRTC socket subsystem (%s)"), *WASM_WEBRTC_SOCKETSUBSYSTEM.ToString());
}

void FWasmWebRTCNetModule::ShutdownModule()
{
	if (SocketSubsystem != nullptr)
	{
		if (FSocketSubsystemModule* SocketSubsystemModule = FModuleManager::GetModulePtr<FSocketSubsystemModule>(TEXT("Sockets")))
		{
			SocketSubsystemModule->UnregisterSocketSubsystem(WASM_WEBRTC_SOCKETSUBSYSTEM);
		}
		SocketSubsystem->Shutdown();
		delete SocketSubsystem;
		SocketSubsystem = nullptr;
	}
}
