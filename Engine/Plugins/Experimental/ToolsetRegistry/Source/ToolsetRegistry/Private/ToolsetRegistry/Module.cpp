// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "ToolsetRegistry/Module.h"

#include "Features/IModularFeatures.h"
#include "Modules/ModuleManager.h"

#include "AsyncFunctionResult/AsyncFunctionResultJsonConverter.h"
#include "ToolsetCore/ToolsetRegistrar.h"
#include "ToolsetRegistry/ToolsetAsyncFunctionResultJsonConverter.h"
#include "ToolsetRegistry/ToolsetRegistrarImpl.h"
#include "ToolsetRegistry/ToolsetRegistry.h"

#define LOCTEXT_NAMESPACE "FToolsetRegistryModule"


//
//  FToolsetRegistryModule
//


FToolsetRegistryModule::FToolsetRegistryModule() = default;
FToolsetRegistryModule::~FToolsetRegistryModule() = default;


/*virtual*/ void FToolsetRegistryModule::StartupModule()
{
	Registry = TUniquePtr<UE::ToolsetRegistry::FToolsetRegistry>(
		new UE::ToolsetRegistry::FToolsetRegistry());

	Registrar = MakeUnique<UE::ToolsetRegistry::FToolsetRegistrarImpl>();
	IModularFeatures::Get().RegisterModularFeature(
		UE::Toolset::IToolsetRegistrar::ModularFeatureName, Registrar.Get());

	JsonConverter = TUniquePtr<UE::ToolsetRegistry::Internal::FToolsetAsyncFunctionResultJsonConverter>(
		new UE::ToolsetRegistry::Internal::FToolsetAsyncFunctionResultJsonConverter());
	IModularFeatures::Get().RegisterModularFeature(
		UE::AsyncFunctionResult::IAsyncFunctionResultJsonConverter::GetModularFeatureName(),
		JsonConverter.Get());
}


/*virtual*/ void FToolsetRegistryModule::ShutdownModule()
{
	// Unregister the feature before the registry it forwards to is destroyed, so nothing can
	// register into a half-destroyed registry.
	if (Registrar)
	{
		IModularFeatures::Get().UnregisterModularFeature(
			UE::Toolset::IToolsetRegistrar::ModularFeatureName, Registrar.Get());
		Registrar.Reset();
	}

	IModularFeatures::Get().UnregisterModularFeature(
		UE::AsyncFunctionResult::IAsyncFunctionResultJsonConverter::GetModularFeatureName(),
		JsonConverter.Get());
	JsonConverter.Reset();

	Registry.Reset();
}


UE::ToolsetRegistry::FToolsetRegistry* FToolsetRegistryModule::GetRegistry()
{
	return Registry.Get();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FToolsetRegistryModule, ToolsetRegistry);
DEFINE_LOG_CATEGORY(LogToolsetRegistry);
