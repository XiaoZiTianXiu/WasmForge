// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CLionSourceCodeAccessModule.h"
#include "Modules/ModuleManager.h"
#include "Features/IModularFeatures.h"
#include "HAL/LowLevelMemTracker.h"

#define LOCTEXT_NAMESPACE "CLionSourceCodeAccessor"

LLM_DEFINE_TAG(CLionSourceCodeAccess);

IMPLEMENT_MODULE(FCLionSourceCodeAccessModule, CLionSourceCodeAccess);

void FCLionSourceCodeAccessModule::ShutdownModule()
{
	// Unbind provider from editor
	IModularFeatures::Get().UnregisterModularFeature(TEXT("SourceCodeAccessor"), &CLionSourceCodeAccessor);
}

void FCLionSourceCodeAccessModule::StartupModule()
{
	LLM_SCOPE_BYTAG(CLionSourceCodeAccess);

	// Quick forced check of availability before anyone touches the module
	CLionSourceCodeAccessor.RefreshAvailability();

	// Bind our source control provider to the editor
	IModularFeatures::Get().RegisterModularFeature(TEXT("SourceCodeAccessor"), &CLionSourceCodeAccessor);
}

bool FCLionSourceCodeAccessModule::SupportsDynamicReloading()
{
	return true;
}

FCLionSourceCodeAccessor& FCLionSourceCodeAccessModule::GetAccessor()
{
	return CLionSourceCodeAccessor;
}

#undef LOCTEXT_NAMESPACE
