// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Modules/ModuleManager.h"

#if WITH_GRDK

#include "Online/OnlineServicesRegistry.h"
#include "Online/OnlineServicesXbl.h"
#include "Online/AuthXbl.h"

namespace UE::Online
{

class FOnlineServicesXblModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
protected:
};

class FOnlineServicesFactoryXbl : public IOnlineServicesFactory
{
public:
	virtual ~FOnlineServicesFactoryXbl() {}
	virtual TSharedPtr<IOnlineServices> Create(FName InInstanceName, FName InInstanceConfigName) override
	{
		return MakeShared<FOnlineServicesXbl>(InInstanceName, InInstanceConfigName);
	}
protected:
};

void FOnlineServicesXblModule::StartupModule()
{
	// Making sure we load the module at this point will avoid errors while cooking
	const FName OnlineServicesInterfaceModuleName = TEXT("OnlineServicesInterface");
	if (!FModuleManager::Get().IsModuleLoaded(OnlineServicesInterfaceModuleName))
	{
		FModuleManager::Get().LoadModuleChecked(OnlineServicesInterfaceModuleName);
	}

	FOnlineServicesRegistry::Get().RegisterServicesFactory(EOnlineServices::Xbox, MakeUnique<FOnlineServicesFactoryXbl>());
	FOnlineIdRegistryRegistry::Get().RegisterAccountIdRegistry(EOnlineServices::Xbox, &FOnlineAccountIdRegistryXbl::Get());
}

void FOnlineServicesXblModule::ShutdownModule()
{
	FOnlineServicesRegistry::Get().UnregisterServicesFactory(EOnlineServices::Xbox);
	FOnlineIdRegistryRegistry::Get().UnregisterAccountIdRegistry(EOnlineServices::Xbox);
}

/* UE::Online */ }

IMPLEMENT_MODULE(UE::Online::FOnlineServicesXblModule, OnlineServicesXbl);

#else

// Without the GDK the module is still enabled by projects, so it must initialize as an empty module rather than fail engine startup
IMPLEMENT_MODULE(FDefaultModuleImpl, OnlineServicesXbl);

#endif // WITH_GRDK
