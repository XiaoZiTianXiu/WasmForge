// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MediaToolset.h"
#include "MediaToolsetInternal.h"
#include "Modules/ModuleManager.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

DEFINE_LOG_CATEGORY(LogMediaToolset);

namespace UE::MediaToolset::Private
{
	FMediaRequestTracker& GetMediaRequests()
	{
		static FMediaRequestTracker Tracker(TEXT("MediaToolset"));
		return Tracker;
	}
}

class FMediaToolsetModule : public IModuleInterface
{
public:
	virtual bool SupportsDynamicReloading() override
	{
		return false;
	}
	virtual void StartupModule() override
	{
		UE::MediaToolset::Private::GetMediaRequests().Initialize();
		UToolsetRegistry::RegisterToolsetClass(UMediaToolset::StaticClass());
	}
	virtual void ShutdownModule() override
	{
		UToolsetRegistry::UnregisterToolsetClass(UMediaToolset::StaticClass());
		UE::MediaToolset::Private::GetMediaRequests().Shutdown();
	}
};
IMPLEMENT_MODULE(FMediaToolsetModule, MediaToolset)
