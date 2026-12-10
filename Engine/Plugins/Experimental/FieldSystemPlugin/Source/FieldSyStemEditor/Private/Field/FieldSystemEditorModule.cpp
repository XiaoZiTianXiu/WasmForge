// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "Field/FieldSystemEditorModule.h"

#include "Field/AssetTypeActions_FieldSystem.h"
#include "Field/FieldSystemEditorStyle.h"

TOptional<FFieldSystemEditorStyle> FFieldSystemEditorStyle::Singleton;

IMPLEMENT_MODULE( IFieldSystemEditorModule, FieldSystemEditor )

void IFieldSystemEditorModule::StartupModule()
{
	FFieldSystemEditorStyle::Get();

	FAssetToolsModule& AssetToolsModule = FAssetToolsModule::GetModule();
	IAssetTools& AssetTools = AssetToolsModule.Get();
	AssetTypeActions_FieldSystem = new FAssetTypeActions_FieldSystem();
	AssetTools.RegisterAssetTypeActions(MakeShareable(AssetTypeActions_FieldSystem));

	if (GIsEditor && !IsRunningCommandlet())
	{
	}
}

void IFieldSystemEditorModule::ShutdownModule()
{
	if (UObjectInitialized())
	{
		FAssetToolsModule& AssetToolsModule = FAssetToolsModule::GetModule();
		IAssetTools& AssetTools = AssetToolsModule.Get();
		AssetTools.UnregisterAssetTypeActions(AssetTypeActions_FieldSystem->AsShared());
	}
}
