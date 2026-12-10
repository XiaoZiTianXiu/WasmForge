// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimToTextureEditorModule.h"

#include "AssetToolsModule.h"
#include "MessageLogModule.h"

#define LOCTEXT_NAMESPACE "AnimToTextureEditor"

DEFINE_LOG_CATEGORY(LogAnimToTextureEditor);

void FAnimToTextureEditorModule::StartupModule()
{
	// Register Log
	FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>("MessageLog");
	FMessageLogInitializationOptions InitOptions;
	InitOptions.bShowFilters = true;
	InitOptions.bShowPages = false;
	InitOptions.bAllowClear = true;
	MessageLogModule.RegisterLogListing("AnimToTextureLog", LOCTEXT("AnimToTextureLog", "AnimToTexture Log"), InitOptions);
}

void FAnimToTextureEditorModule::ShutdownModule()
{
	FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>("MessageLog");
	MessageLogModule.UnregisterLogListing("AnimToTextureLog");
}

IMPLEMENT_MODULE(FAnimToTextureEditorModule, AnimToTextureEditor)

#undef LOCTEXT_NAMESPACE
