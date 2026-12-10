// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaEditorCoreModule.h"
#include "AvaEditorExtensionTypeRegistry.h"
#include "LevelEditor/AvaLevelEditorCommands.h"

IMPLEMENT_MODULE(FAvaEditorCoreModule, AvalancheEditorCore)

void FAvaEditorCoreModule::StartupModule()
{
	FAvaLevelEditorCommands::Register();
}

void FAvaEditorCoreModule::ShutdownModule()
{
	FAvaLevelEditorCommands::Unregister();
	FAvaEditorExtensionTypeRegistry::Get().Shutdown();
}

IAvaEditorCoreModule::FOnExtendEditorToolbar& FAvaEditorCoreModule::GetOnExtendEditorToolbar()
{
	return OnExtendEditorToolbar;
}
