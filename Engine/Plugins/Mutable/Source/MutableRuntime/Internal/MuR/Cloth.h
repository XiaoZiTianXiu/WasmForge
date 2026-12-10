// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/RefCounted.h"
#include "PassthroughObject.h"
#include "ClothingAsset.h"
#include "MemoryTrackingAllocationPolicy.h"
#include "MeshBufferSet.h"
#include "Rendering/SkeletalMeshVertexClothBuffer.h"

#define UE_API MUTABLERUNTIME_API


namespace UE::Mutable::Private
{
	class FCloth : public FResource
	{
	public:
		FCloth() = default;

		FCloth(const FCloth& Other) = default;
		
		FCloth& operator=(const FCloth& Other) = default;

		UE_API bool operator==(const FCloth& Other) const;
		
		UE_API virtual int32 GetDataSize() const override;
		
		UE_API void Serialise(FOutputArchive& Ar) const;
		UE_API void Unserialise(FInputArchive& Ar);
		
		UE_API bool IsValid() const;
	
		int32 AssetLODIndex = -1;
		TArray<FMeshToMeshVertData, FDefaultMemoryTrackingAllocator<MemoryCounters::FMeshMemoryCounter>> Data;
		
		/** Id of the clothing asset. This is the identity of the asset at compile time. */
		PASSTHROUGH_ID ClothingAssetId = PASSTHROUGH_ID_INVALID;

		/** Future to the clothing asset, only requested at run-time. */
		UE::Tasks::TTask<TStrongObjectPtr<UClothingAssetBase>> ClothingAsset;
	};
}


#undef UE_API
