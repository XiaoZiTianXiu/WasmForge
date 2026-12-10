// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "AssetRegistry/AssetDependencyGatherer.h"
#include "AssetRegistry/AssetData.h"
#include "Engine/World.h"

class FExternalAssetDependencyGatherer : public IAssetDependencyGatherer
{
public:	
	FExternalAssetDependencyGatherer() = default;
	virtual ~FExternalAssetDependencyGatherer() = default;

	ENGINE_API virtual void GatherDependencies(FGatherDependenciesContext& Context) const override;
};

#endif
