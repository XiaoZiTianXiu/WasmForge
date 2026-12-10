// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ToolMenus.h"
#include "AssetRegistry/AssetData.h"

namespace PCGEditorMenuUtils
{
	PCGEDITOR_API FToolMenuSection& CreatePCGSection(UToolMenu* Menu);
	PCGEDITOR_API void CreateOrUpdatePCGAssetFromMenu(UToolMenu* Menu, TArray<FAssetData>& Assets);
}