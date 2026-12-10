// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SparseVolumeTexture/SparseVolumeTextureData.h"

namespace UE::Interchange
{
	// Contains everything we need to use as source data for a SparseVolumeTexture asset
	struct FVolumePayloadData
	{
		virtual ~FVolumePayloadData() = default;
		FVolumePayloadData() = default;
		FVolumePayloadData(FVolumePayloadData&&) = default;
		FVolumePayloadData& operator=(FVolumePayloadData&&) = default;

		FVolumePayloadData(const FVolumePayloadData&) = delete;
		FVolumePayloadData& operator=(const FVolumePayloadData&) = delete;

	public:
		UE::SVT::FTextureData TextureData;
		FTransform Transform;
	};
}	 // namespace UE::Interchange
