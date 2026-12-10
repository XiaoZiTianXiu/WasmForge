// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// PlatformCreateDynamicRHI for Wasm, as RHI/Private/Linux/LinuxDynamicRHI.cpp does for
// Vulkan: one RHI (WebGPU) at one feature level (ES3_1).

#include "DynamicRHI.h"
#include "RHI.h"
#include "Misc/App.h"
#include "Modules/ModuleManager.h"

FDynamicRHI* PlatformCreateDynamicRHI()
{
	IDynamicRHIModule* Module = FModuleManager::LoadModulePtr<IDynamicRHIModule>(TEXT("WebGPURHI"));
	if (!Module || !Module->IsSupported(ERHIFeatureLevel::ES3_1))
	{
		UE_LOGF(LogRHI, Fatal, "This browser has no usable WebGPU adapter (WebGPURHI not supported)");
		return nullptr;
	}
	FApp::SetGraphicsRHI(TEXT("WebGPU"));
	return Module->CreateRHI(ERHIFeatureLevel::ES3_1);
}
