// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Internationalization/Internationalization.h"
#include "IWFCoreStore.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "Templates/UniquePtr.h"
#include "UObject/NameTypes.h"
#include "WFCoreBackendRegistry.h"
#include "WFSQLiteDB.h"
#include "WFSQLiteLog.h"

#define LOCTEXT_NAMESPACE "WFSQLiteModule"

DEFINE_LOG_CATEGORY(LogWidgetFinderSQLite);

namespace UE::WidgetFinderSQLite::Private
{
	static const FLazyName BackendId = "SQLite";

	/**
	 * Self-registers its IStore factory with the shared backend registry, so the tool can create
	 * a SQLite store without depending on this module.
	 */
	class FWidgetFinderSQLiteModule : public IModuleInterface
	{
	public:
		virtual void StartupModule() override
		{
			using namespace UE::WidgetFinder;

			FBackendDescriptor Backend;
			Backend.Id = BackendId;
			Backend.DisplayName = LOCTEXT("SQLiteBackendName", "SQLite (in-memory)");
			Backend.Priority = 50; // fallback: always opens, but loses to TEDS where TEDS is available
			Backend.Factory = []() -> TUniquePtr<IStore>
			{
				return MakeUnique<FSQLiteDB>();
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

IMPLEMENT_MODULE(UE::WidgetFinderSQLite::Private::FWidgetFinderSQLiteModule, WidgetFinderSQLite);
