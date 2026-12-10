// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "MaterialCache/MaterialCacheVirtualTexture.h"

namespace UE::MeshPartition
{
	MESHPARTITION_API bool IsMaterialCacheEnabled(UWorld* World);
	
	MESHPARTITION_API void UpdateMaterialCacheTextures(
		class USceneComponent* Owner,
		class UMaterialInterface* Material,
		const FIntPoint& TileCount,
		TArray<TObjectPtr<UMaterialCacheVirtualTexture>>& Textures
	);
}
