// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StormSyncAvaBridgeEditor.h"
#include "Modules/ModuleManager.h"
#include "StormSyncAvaBridgeEditorLog.h"
#include "StormSyncAvaRundownExtender.h"

DEFINE_LOG_CATEGORY(LogStormSyncAvaBridgeEditor);

void FStormSyncAvaBridgeEditorModule::StartupModule()
{
	RundownExtender = MakeShared<FStormSyncAvaRundownExtender>();
}

void FStormSyncAvaBridgeEditorModule::ShutdownModule()
{
	RundownExtender.Reset();
}

IMPLEMENT_MODULE(FStormSyncAvaBridgeEditorModule, StormSyncAvaBridgeEditor)
