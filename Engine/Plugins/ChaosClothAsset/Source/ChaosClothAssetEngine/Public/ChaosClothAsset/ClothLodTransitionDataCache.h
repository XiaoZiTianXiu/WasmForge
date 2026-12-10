// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Misc/SecureHash.h"
#include "SkeletalMeshTypes.h"
#include "ClothLodTransitionDataCache.generated.h"

USTRUCT()
struct FChaosClothAssetLodTransitionDataCache
{
	GENERATED_BODY()

	/** Hash of this model. Require valid hash of Up and Down models to be able to re-use the transition data.**/
	FMD5Hash ModelHash;

	/** LOD Transition mesh to mesh skinning weights. */
	TArray<FMeshToMeshVertData> LODTransitionUpData;
	TArray<FMeshToMeshVertData> LODTransitionDownData;

	// Custom serialize for MD5Hash
	bool Serialize(FArchive& Ar);
};

template<>
struct TStructOpsTypeTraits<FChaosClothAssetLodTransitionDataCache> : public TStructOpsTypeTraitsBase2<FChaosClothAssetLodTransitionDataCache>
{
	enum
	{
		WithSerializer = true,
	};
};
