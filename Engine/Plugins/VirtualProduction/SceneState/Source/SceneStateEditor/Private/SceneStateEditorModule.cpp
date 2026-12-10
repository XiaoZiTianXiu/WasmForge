// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateEditorModule.h"
#include "Misc/CoreDelegates.h"
#include "Modules/ModuleManager.h"
#include "SceneStateEditorLog.h"
#include "Tasks/SceneStateTaskDescRegistry.h"

DEFINE_LOG_CATEGORY(LogSceneStateEditor);

IMPLEMENT_MODULE(FSceneStateEditorModule, SceneStateEditor)

void FSceneStateEditorModule::StartupModule()
{
	OnPostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddRaw(this, &FSceneStateEditorModule::OnPostEngineInit);
}

void FSceneStateEditorModule::ShutdownModule()
{
	FCoreDelegates::GetOnPostEngineInit().Remove(OnPostEngineInitHandle);
	OnPostEngineInitHandle.Reset();
}

void FSceneStateEditorModule::OnPostEngineInit()
{
	FSceneStateTaskDescRegistry::GlobalRegistry.CacheTaskDescs();
}
