// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetDefinition_DataRegistry.h"
#include "DataRegistryEditorToolkit.h"

EAssetCommandResult UAssetDefinition_DataRegistry::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	for (UDataRegistry* DataRegistry : OpenArgs.LoadObjects<UDataRegistry>())
	{
		FDataRegistryEditorToolkit::CreateEditor(EToolkitMode::Standalone, OpenArgs.ToolkitHost, DataRegistry);
	}
	return EAssetCommandResult::Handled;
}
