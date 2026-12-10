// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Internationalization/Internationalization.h"
#include "IWFCoreStore.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Templates/UniquePtr.h"
#include "UObject/NameTypes.h"
#include "WFCoreBackendRegistry.h"
#include "WFTEDSLog.h"
#include "WFTEDSStore.h"

#define LOCTEXT_NAMESPACE "WFTEDSModule"

DEFINE_LOG_CATEGORY(LogWidgetFinderTEDS);

namespace UE::WidgetFinderTEDS::Private
{
	static const FLazyName BackendId = "TEDS";

	/**
	 * Self-registers its IStore factory with the shared backend registry, above SQLite so it is
	 * the default wherever Editor Data Storage exists. The service falls back to SQLite when TEDS can't open.
	 */
	class FWidgetFinderTEDSModule : public IModuleInterface
	{
	public:
		virtual void StartupModule() override
		{
			using namespace UE::WidgetFinder;

			FBackendDescriptor Backend;
			Backend.Id = BackendId;
			Backend.DisplayName = LOCTEXT("TEDSBackendName", "Editor Data Storage (TEDS)");
			Backend.Priority = 100; // above SQLite (50)
			Backend.Factory = []() -> TUniquePtr<IStore>
			{
				return MakeUnique<FTEDSStore>();
			};
			FBackendRegistry::Get().RegisterBackend(MoveTemp(Backend));
		}

		virtual void ShutdownModule() override
		{
			WidgetFinder::FBackendRegistry::Get().UnregisterBackend(BackendId);
		}
	};
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(UE::WidgetFinderTEDS::Private::FWidgetFinderTEDSModule, WidgetFinderTEDS);
