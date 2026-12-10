// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterFillDerivedDataCacheModule.h"

#include "DisplayClusterFillDerivedDataCacheLog.h"
#include "DisplayClusterFillDerivedDataCacheWorker.h"

#include "Commandlets/DerivedDataCacheCommandlet.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Interfaces/IProjectManager.h"
#include "Modules/ModuleManager.h"
#include "ToolMenu.h"
#include "ToolMenus.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "FDisplayClusterFillDerivedDataCacheModule"

FDisplayClusterFillDerivedDataCacheModule& FDisplayClusterFillDerivedDataCacheModule::Get()
{
	return FModuleManager::GetModuleChecked<FDisplayClusterFillDerivedDataCacheModule>("DisplayClusterFillDerivedDataCache");
}

void FDisplayClusterFillDerivedDataCacheModule::StartupModule()
{
	FCoreDelegates::OnFEngineLoopInitComplete.AddRaw(this, &FDisplayClusterFillDerivedDataCacheModule::OnFEngineLoopInitComplete);
}

void FDisplayClusterFillDerivedDataCacheModule::OnFEngineLoopInitComplete()
{
	UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Build");

	FToolMenuSection& Section = Menu->FindOrAddSection("LevelEditorAutomation");
		
	Section.AddMenuEntry(
		"FillDerivedDataCache",
		LOCTEXT("FillDerivedDataCache", "Fill Derived Data Cache (Prepare all Shaders)"),
		LOCTEXT("FillDerivedDataCacheTooltip", "Prepare all shaders and preprocess Nanite and other heavy data ahead of time for all assets in this project for all checked platforms in Project Settings > Supported Platforms. \nThis is useful to avoid shader compilation and pop-in when opening a level or running PIE/Standalone. \nNote that this operation can take a very long time to complete and can take up a lot of disk space, depending on the size of your project."),
		FSlateIcon(),
		FUIAction(
			FExecuteAction::CreateRaw(this, &FDisplayClusterFillDerivedDataCacheModule::CreateAsyncTaskWorker),
			FCanExecuteAction::CreateLambda([this]() { return !IsWorkerRunning(); })));
}

void FDisplayClusterFillDerivedDataCacheModule::ShutdownModule()
{
	UToolMenus::UnregisterOwner(this);
	FCoreDelegates::OnFEngineLoopInitComplete.RemoveAll(this);

	if (AsyncTaskWorker)
	{
		AsyncTaskWorker->CancelTask();
		AsyncTaskWorker = nullptr;
	}
}

void FDisplayClusterFillDerivedDataCacheModule::CreateAsyncTaskWorker()
{
	StartWorker(MakeUnique<FDisplayClusterFillDerivedDataCacheWorker>());
}

bool FDisplayClusterFillDerivedDataCacheModule::StartWorker(TUniquePtr<FDisplayClusterFillDerivedDataCacheWorker> InWorker)
{
	if (!InWorker.IsValid())
	{
		return false;
	}

	if (IsWorkerRunning())
	{
		UE_LOGF(LogDisplayClusterFillDerivedDataCache, Display, "A Fill Derived Data Cache run is already in progress");
		return false;
	}

	if (!InWorker->Start())
	{
		return false;
	}

	// The previous worker has completed; destroying it releases its notification
	AsyncTaskWorker = MoveTemp(InWorker);
	return true;
}

bool FDisplayClusterFillDerivedDataCacheModule::IsWorkerRunning() const
{
	return AsyncTaskWorker.IsValid() && AsyncTaskWorker->IsRunning();
}

bool FDisplayClusterFillDerivedDataCacheModule::CancelWorker()
{
	if (!IsWorkerRunning())
	{
		return false;
	}

	AsyncTaskWorker->Cancel();
	return true;
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FDisplayClusterFillDerivedDataCacheModule, DisplayClusterFillDerivedDataCache)
