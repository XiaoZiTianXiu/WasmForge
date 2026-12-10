// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "AssetRegistry/AssetDependencyGatherer.h"

class FGameFeatureDataAssetDependencyGatherer : public IAssetDependencyGatherer
{
public:
	
	FGameFeatureDataAssetDependencyGatherer() = default;
	virtual ~FGameFeatureDataAssetDependencyGatherer() = default;

	virtual void GatherDependencies(FGatherDependenciesContext& Context) const override;
};

#endif
