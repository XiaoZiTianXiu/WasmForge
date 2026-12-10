// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GaussianSplatEditorModule.h"

#include "Interfaces/IPluginManager.h"

#define LOCTEXT_NAMESPACE "GaussianSplatEditorModule"

void FGaussianSplatEditorModule::StartupModule()
{
	if (IPluginManager::Get().FindEnabledPlugin(TEXT("Niagara")))
	{
		FModuleManager::Get().LoadModule(TEXT("GaussianSplatNiagaraEditor"));
	}
}

void FGaussianSplatEditorModule::ShutdownModule()
{
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FGaussianSplatEditorModule, GaussianSplatEditor)
