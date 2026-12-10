// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WEModule.h"
#include "Modules/ModuleManager.h"
#include "WELog.h"
#include "WESubsystem.h"

DEFINE_LOG_CATEGORY(LogWidgetExecutor);

namespace UE::WidgetExecutor::Private
{
	void FWidgetExecutorModule::StartupModule()
	{
		/**
		 * Registering a toolset with AIRuntimeCallable tools is also what lets them run in cooked builds: ToolsetRegistry
		 * then generates the manifest for this plugin at cook time.
		 */
		ToolsetRegistration.Emplace(UWidgetExecutorSubsystem::StaticClass());
	}

	void FWidgetExecutorModule::ShutdownModule()
	{
		ToolsetRegistration.Reset();
	}
}

IMPLEMENT_MODULE(UE::WidgetExecutor::Private::FWidgetExecutorModule, WidgetExecutor);
