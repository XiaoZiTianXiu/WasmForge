// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "ChaosOutfitAsset/OutfitAsset.h"

class FSkeletalMeshLODModel;
class FSkeletalMeshLODRenderData;

/**
 * Builder utility struct, nested struct of UChaosOutfitAsset.
 * Converts merged FSkeletalMeshLODRenderData into FSkeletalMeshLODModel, applying platform-specific bone influence conforming.
 * This is the reverse of BuildFromLODModel().
 */
struct UChaosOutfitAsset::FBuilder
{
	/** Convert one LOD of merged render data into an FSkeletalMeshLODModel for the specified target platform. */
	static void BuildLod(
		FSkeletalMeshLODModel& OutLODModel,
		const FSkeletalMeshLODRenderData& SourceLODRenderData,
		const ITargetPlatform* TargetPlatform);
};

#endif  // #if WITH_EDITOR
