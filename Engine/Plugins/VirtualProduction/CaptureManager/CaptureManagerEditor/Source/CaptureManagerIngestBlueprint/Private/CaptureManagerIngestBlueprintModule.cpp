// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureManagerIngestBlueprintModule.h"
#include "CaptureManagerIngestBlueprintLibrary.h"
#include "CaptureManagerIngestDispatcher.h"

#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"

void FCaptureManagerIngestBlueprintModule::StartupModule()
{
	Dispatcher = MakeUnique<UE::CaptureManager::FCaptureManagerIngestDispatcher>();
	ToolsetRegistration.Emplace(UCaptureManagerIngestBlueprintLibrary::StaticClass());

	// Before the exit destroys every UObject, which running ingests still use.
	FCoreDelegates::OnEnginePreExit.AddRaw(this, &FCaptureManagerIngestBlueprintModule::OnEnginePreExit);
}

void FCaptureManagerIngestBlueprintModule::ShutdownModule()
{
	FCoreDelegates::OnEnginePreExit.RemoveAll(this);

	ToolsetRegistration.Reset();

	if (Dispatcher)
	{
		Dispatcher->Shutdown();
	}
	Dispatcher.Reset();
}

UE::CaptureManager::FCaptureManagerIngestDispatcher& FCaptureManagerIngestBlueprintModule::GetDispatcher()
{
	return *Dispatcher;
}

void FCaptureManagerIngestBlueprintModule::OnEnginePreExit()
{
	if (Dispatcher)
	{
		Dispatcher->Shutdown();
	}
}

IMPLEMENT_MODULE(FCaptureManagerIngestBlueprintModule, CaptureManagerIngestBlueprint)
