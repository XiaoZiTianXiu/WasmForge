// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_StringTable.h"
#include "StringTableEditorModule.h"
#include "Modules/ModuleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AssetDefinition_StringTable)

#define LOCTEXT_NAMESPACE "AssetTypeActions"

EAssetCommandResult UAssetDefinition_StringTable::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	FStringTableEditorModule& StringTableEditorModule = FModuleManager::LoadModuleChecked<FStringTableEditorModule>("StringTableEditor");

	for (UStringTable* StringTable : OpenArgs.LoadObjects<UStringTable>())
	{
		StringTableEditorModule.CreateStringTableEditor(OpenArgs.GetToolkitMode(), OpenArgs.ToolkitHost, StringTable);
	}

	return EAssetCommandResult::Handled;
}

#undef LOCTEXT_NAMESPACE
