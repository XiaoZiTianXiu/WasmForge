// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineRuntimeModule.h"
#include "AnimGenOfflineGeneratorComponentTypes.h"
#include "AnimGenOfflineComponentLocator.h"
#include "AnimGenOfflineResolvedCharacter.h"
#include "IUniversalObjectLocatorModule.h"
#include "Modules/ModuleManager.h"

namespace UE::AnimGenOffline
{
	void FAnimGenOfflineRuntimeModule::StartupModule()
	{
		FAnimGenOfflineResolvedCharacter::InitializeSignatureCache();
		using namespace UE::UniversalObjectLocator;
		IUniversalObjectLocatorModule& LocatorModule = FModuleManager::LoadModuleChecked<IUniversalObjectLocatorModule>("UniversalObjectLocator");
		FFragmentTypeParameters Parameters("animgencomponent", NSLOCTEXT("AnimGenOffline", "ComponentLocator", "Character Main Mesh"));
		FAnimGenOfflineComponentLocator::FragmentType = LocatorModule.RegisterFragmentType<FAnimGenOfflineComponentLocator>(Parameters);
	}

	void FAnimGenOfflineRuntimeModule::ShutdownModule()
	{
		// Tear down the component type registration so nothing dangles in the global component
		// registry after a module unload or hot reload.
		FAnimGenOfflineResolvedCharacter::ResetSignatureCache();
		FAnimGenOfflineGeneratorComponentTypes::Destroy();
		if (UE::UniversalObjectLocator::IUniversalObjectLocatorModule* LocatorModule = FModuleManager::GetModulePtr<UE::UniversalObjectLocator::IUniversalObjectLocatorModule>("UniversalObjectLocator"))
		{
			LocatorModule->UnregisterFragmentType(FAnimGenOfflineComponentLocator::FragmentType);
		}
	}

	IMPLEMENT_MODULE(FAnimGenOfflineRuntimeModule, AnimGenOfflineRuntime)
} // namespace UE::AnimGenOffline
