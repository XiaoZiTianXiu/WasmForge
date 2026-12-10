// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataChartsEditor.h"
#include "DataChartsPlacement.h"
#include "DataChartsStyle.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "FDataChartsEditorModule"

void FDataChartsEditorModule::StartupModule()
{
	FDataChartsStyle::Initialize();
	FDataChartsPlacement::RegisterPlacement();
}

void FDataChartsEditorModule::ShutdownModule()
{
	FDataChartsStyle::Shutdown();
	FDataChartsPlacement::UnregisterPlacement();
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FDataChartsEditorModule, DataChartsEditor)
