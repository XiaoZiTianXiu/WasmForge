// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNERuntimeBasicCpuModule.h"
#include "NNE.h"
#include "NNERuntimeBasicCpu.h"
#include "UObject/WeakInterfacePtr.h"

void FNNERuntimeBasicCpuModule::StartupModule()
{
	// NNE runtime startup
	NNERuntimeBasicCpu = NewObject<UNNERuntimeBasicCpuImpl>();
	if (NNERuntimeBasicCpu.IsValid())
	{
		TWeakInterfacePtr<INNERuntime> RuntimeCPUInterface(NNERuntimeBasicCpu.Get());

		NNERuntimeBasicCpu->AddToRoot();
		UE::NNE::RegisterRuntime(RuntimeCPUInterface);
	}
}

void FNNERuntimeBasicCpuModule::ShutdownModule()
{
	// NNE runtime shutdown
	if (NNERuntimeBasicCpu.IsValid())
	{
		TWeakInterfacePtr<INNERuntime> RuntimeCPUInterface(NNERuntimeBasicCpu.Get());

		UE::NNE::UnregisterRuntime(RuntimeCPUInterface);
		NNERuntimeBasicCpu.Reset();
	}
}

IMPLEMENT_MODULE(FNNERuntimeBasicCpuModule, NNERuntimeBasicCpu);
