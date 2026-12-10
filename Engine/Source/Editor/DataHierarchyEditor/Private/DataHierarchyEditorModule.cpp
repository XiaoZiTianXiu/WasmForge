// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataHierarchyEditorModule.h"

#include "DataHierarchyEditorCommands.h"
#include "DataHierarchyEditorStyle.h"

#define LOCTEXT_NAMESPACE "DataHierarchyEditor"

DEFINE_LOG_CATEGORY(LogDataHierarchyEditor)

void FDataHierarchyEditorModule::StartupModule()
{
    FDataHierarchyEditorStyle::Register();
	FDataHierarchyEditorCommands::Register();
}

void FDataHierarchyEditorModule::ShutdownModule()
{
	FDataHierarchyEditorCommands::Unregister();
    FDataHierarchyEditorStyle::Shutdown();
}

#undef LOCTEXT_NAMESPACE
    
IMPLEMENT_MODULE(FDataHierarchyEditorModule, DataHierarchyEditor)
