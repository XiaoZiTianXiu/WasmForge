// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeneSplicerEditor.h"

#define LOCTEXT_NAMESPACE "FGeneSplicerEditorModule"

void FGeneSplicerEditorModule::StartupModule()
{
	GenePoolAssetTypeActions = MakeShared<FGenePoolAssetTypeActions>();
	FAssetToolsModule::GetModule().Get().RegisterAssetTypeActions(GenePoolAssetTypeActions.ToSharedRef());
}

void FGeneSplicerEditorModule::ShutdownModule()
{
	if (!FModuleManager::Get().IsModuleLoaded("AssetTools")) return;
	FAssetToolsModule::GetModule().Get().UnregisterAssetTypeActions(GenePoolAssetTypeActions.ToSharedRef());
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FGeneSplicerEditorModule, GeneSplicerEditor)