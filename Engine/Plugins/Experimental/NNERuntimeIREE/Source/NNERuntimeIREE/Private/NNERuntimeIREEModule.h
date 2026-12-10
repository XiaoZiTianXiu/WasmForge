// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modules/ModuleInterface.h"

#ifdef WITH_NNE_RUNTIME_IREE
#include "NNERuntimeIREE.h"
#include "UObject/WeakObjectPtrTemplates.h"

#endif // WITH_NNE_RUNTIME_IREE

class FNNERuntimeIREEModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	void* DllHandle{};

#ifdef WITH_NNE_RUNTIME_IREE
	TWeakObjectPtr<UNNERuntimeIREECpu> NNERuntimeIREECpu;
	TWeakObjectPtr<UNNERuntimeIREECuda> NNERuntimeIREECuda;
	TWeakObjectPtr<UNNERuntimeIREEVulkan> NNERuntimeIREEVulkan;
	TWeakObjectPtr<UNNERuntimeIREERdg> NNERuntimeIREERdg;
	TSharedPtr<UE::NNERuntimeIREE::Private::FEnvironment> Environment;
#endif // WITH_NNE_RUNTIME_IREE
};
