// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class UClothingAssetCommon;

// Base clothing actor just needs a link back to its parent asset, everything else defined by derived simulation
class FClothingActorBase
{
public:

	// Link back to parent asset
	UClothingAssetCommon* AssetCreatedFrom;
};
