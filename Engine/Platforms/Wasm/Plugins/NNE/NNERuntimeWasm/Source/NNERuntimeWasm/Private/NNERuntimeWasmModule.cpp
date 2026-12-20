// Copyright Epic Games, Inc. All Rights Reserved.

#include "Modules/ModuleManager.h"
#include "NNE.h"
#include "NNERuntimeWasm.h"
#include "UObject/WeakInterfacePtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class FNNERuntimeWasmModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
#if PLATFORM_WASM
		RuntimeCpu = NewObject<UNNERuntimeWasmCpuRuntime>();
		RuntimeGpu = NewObject<UNNERuntimeWasmGpuRuntime>();
#else
		// Host Editor/Cooker registers cook-only INNERuntime objects for Wasm target cooking.
		RuntimeCpu = NewObject<UNNERuntimeWasmCpu>();
		RuntimeGpu = NewObject<UNNERuntimeWasmGpu>();
#endif

		if (RuntimeCpu.IsValid())
		{
			RuntimeCpu->AddToRoot();
			TWeakInterfacePtr<INNERuntime> RuntimeInterface(RuntimeCpu.Get());
			UE::NNE::RegisterRuntime(RuntimeInterface);
		}

		if (RuntimeGpu.IsValid())
		{
			RuntimeGpu->AddToRoot();
			TWeakInterfacePtr<INNERuntime> RuntimeInterface(RuntimeGpu.Get());
			UE::NNE::RegisterRuntime(RuntimeInterface);
		}
	}

	virtual void ShutdownModule() override
	{
		if (RuntimeGpu.IsValid())
		{
			TWeakInterfacePtr<INNERuntime> RuntimeInterface(RuntimeGpu.Get());
			UE::NNE::UnregisterRuntime(RuntimeInterface);
			RuntimeGpu->RemoveFromRoot();
			RuntimeGpu.Reset();
		}

		if (RuntimeCpu.IsValid())
		{
			TWeakInterfacePtr<INNERuntime> RuntimeInterface(RuntimeCpu.Get());
			UE::NNE::UnregisterRuntime(RuntimeInterface);
			RuntimeCpu->RemoveFromRoot();
			RuntimeCpu.Reset();
		}
	}

private:
	TWeakObjectPtr<UNNERuntimeWasmCpu> RuntimeCpu;
	TWeakObjectPtr<UNNERuntimeWasmGpu> RuntimeGpu;
};

IMPLEMENT_MODULE(FNNERuntimeWasmModule, NNERuntimeWasm);
