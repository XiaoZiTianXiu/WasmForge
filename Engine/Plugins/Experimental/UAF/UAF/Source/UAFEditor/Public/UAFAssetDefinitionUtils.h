// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AssetDefinition.h"

#define UE_API UAFEDITOR_API

namespace UE::UAF::Editor
{
	/**
	 * Spawn an SUAFDiff window for any UUAFRigVMAsset-derived asset pair.
	 * @param AssetTypeDisplayName Localised type name (e.g. "UAF System"), used to form the window title.
	 */
	UE_API EAssetCommandResult PerformUAFAssetDiff(const FAssetDiffArgs& DiffArgs, const FText& AssetTypeDisplayName);
}

#undef UE_API