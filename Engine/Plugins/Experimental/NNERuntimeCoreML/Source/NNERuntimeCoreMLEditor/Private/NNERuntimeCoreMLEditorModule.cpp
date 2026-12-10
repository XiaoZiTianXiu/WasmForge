// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNERuntimeCoreMLEditorModule.h"
#include "NNERuntimeCoreMLLog.h"

#define LOCTEXT_NAMESPACE "FNNERuntimeCoreMLEditorModule"

void FNNERuntimeCoreMLEditorModule::StartupModule()
{
}

void FNNERuntimeCoreMLEditorModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FNNERuntimeCoreMLEditorModule, NNERuntimeCoreMLEditor)
