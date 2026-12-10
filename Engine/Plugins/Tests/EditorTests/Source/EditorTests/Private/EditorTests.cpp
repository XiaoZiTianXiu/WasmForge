// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorTests.h"
#include "Modules/ModuleManager.h"

static const FName EditorTestsTabName("EditorTests");

#define LOCTEXT_NAMESPACE "FEditorTestsModule"

void FEditorTestsModule::StartupModule()
{
}

void FEditorTestsModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FEditorTestsModule, EditorTests)
