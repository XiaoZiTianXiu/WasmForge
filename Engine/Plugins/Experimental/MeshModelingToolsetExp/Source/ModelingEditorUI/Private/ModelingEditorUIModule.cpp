// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelingEditorUIModule.h"

#include "PropertyEditorModule.h"

#define LOCTEXT_NAMESPACE "FModelingEditorUIModule"

void FModelingEditorUIModule::StartupModule()
{
}

void FModelingEditorUIModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FModelingEditorUIModule, ModelingEditorUI)