// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "NaniteGroomAsset.h"

#if WITH_EDITOR

#include "GroomAsset.h"
#include "Rendering/NaniteResources.h"

#define UE_API HAIRSTRANDSCORE_API

class FGroomAssetNaniteBuilder
{
public:
	FGroomAssetNaniteBuilder() = default;

	UE_API bool Build(
		TPimplPtr<Nanite::FResources>& OutNaniteResourcesPtr,
		FCurveSkinningData& OutGuideData,
		const FHairDescription& InHairDescription);

	~FGroomAssetNaniteBuilder() = default;
};

#undef UE_API

#endif // WITH_EDITOR
