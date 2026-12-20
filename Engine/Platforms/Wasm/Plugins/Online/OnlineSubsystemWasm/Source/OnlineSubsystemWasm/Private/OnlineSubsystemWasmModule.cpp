// Copyright Epic Games, Inc. All Rights Reserved.

#include "OnlineSubsystemWasmModule.h"
#include "OnlineSubsystemWasm.h"
#include "OnlineSubsystemModule.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_MODULE(FOnlineSubsystemWasmModule, OnlineSubsystemWasm);

/**
 * Factory creating instances of FOnlineSubsystemWasm.
 */
class FOnlineFactoryWasm : public IOnlineFactory
{
public:
	FOnlineFactoryWasm() = default;
	virtual ~FOnlineFactoryWasm() = default;

	virtual IOnlineSubsystemPtr CreateSubsystem(FName InstanceName) override
	{
		FOnlineSubsystemWasmPtr OnlineSub = MakeShared<FOnlineSubsystemWasm, ESPMode::ThreadSafe>(InstanceName);
		if (OnlineSub->IsEnabled())
		{
			if (!OnlineSub->Init())
			{
				UE_LOG_ONLINE(Warning, TEXT("OnlineSubsystemWasm failed to initialize!"));
				OnlineSub->Shutdown();
				OnlineSub.Reset();
			}
		}
		else
		{
			UE_LOG_ONLINE(Verbose, TEXT("OnlineSubsystemWasm is disabled by configuration."));
			OnlineSub->Shutdown();
			OnlineSub.Reset();
		}
		return OnlineSub;
	}
};

void FOnlineSubsystemWasmModule::StartupModule()
{
	WasmFactory = new FOnlineFactoryWasm();

	FOnlineSubsystemModule& OSS = FModuleManager::LoadModuleChecked<FOnlineSubsystemModule>("OnlineSubsystem");
	OSS.RegisterPlatformService(WASM_SUBSYSTEM, WasmFactory);
}

void FOnlineSubsystemWasmModule::ShutdownModule()
{
	if (FModuleManager::Get().IsModuleLoaded("OnlineSubsystem"))
	{
		FOnlineSubsystemModule& OSS = FModuleManager::GetModuleChecked<FOnlineSubsystemModule>("OnlineSubsystem");
		OSS.UnregisterPlatformService(WASM_SUBSYSTEM);
	}

	delete WasmFactory;
	WasmFactory = nullptr;
}
