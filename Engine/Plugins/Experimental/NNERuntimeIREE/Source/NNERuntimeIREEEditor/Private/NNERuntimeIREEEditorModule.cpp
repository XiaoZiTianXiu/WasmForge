// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNERuntimeIREEEditorModule.h"
#include "NNERuntimeIREELog.h"

#define LOCTEXT_NAMESPACE "FNNERuntimeIREEEditorModule"

void FNNERuntimeIREEEditorModule::StartupModule()
{
}

void FNNERuntimeIREEEditorModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FNNERuntimeIREEEditorModule, NNERuntimeIREEEditor)