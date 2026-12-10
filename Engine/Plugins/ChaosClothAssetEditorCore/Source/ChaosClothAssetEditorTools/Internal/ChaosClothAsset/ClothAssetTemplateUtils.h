// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

class UClass;

namespace UE::Chaos::ClothAsset
{
	/** Register the standard cloth dataflow templates against AssetClass. Use for any asset class
	 *  that consumes cloth dataflow output (UChaosClothAsset, UDeformableAsset). Call from StartupModule. */
	CHAOSCLOTHASSETEDITORTOOLS_API void RegisterClothAssetTemplates(const UClass* AssetClass);
}
