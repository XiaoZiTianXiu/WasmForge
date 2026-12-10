// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class UGeometryCache;
class UGeometryCacheTrack;
class UGeometryCacheTrackStreamable;
struct FGeometryCacheMeshData;

namespace UE::MLDeformer
{
	/** Synchronous game thread reads with bounded compressed storage and no render thread mappings. */
	class FMLDeformerGeomCacheReader
	{
	public:
		MLDEFORMERFRAMEWORKEDITOR_API explicit FMLDeformerGeomCacheReader(uint32 InMaxRetainedBufferBytes = 16 * 1024 * 1024);
		MLDEFORMERFRAMEWORKEDITOR_API ~FMLDeformerGeomCacheReader();

		/** Copies track metadata and the retention limit with independent, initially empty storage. */
		MLDEFORMERFRAMEWORKEDITOR_API FMLDeformerGeomCacheReader(const FMLDeformerGeomCacheReader& Other);
		MLDEFORMERFRAMEWORKEDITOR_API FMLDeformerGeomCacheReader& operator=(const FMLDeformerGeomCacheReader& Other);

		/** Prepares chunk indices without retaining assets. Call again after replacing training tracks. */
		MLDEFORMERFRAMEWORKEDITOR_API void Init(UGeometryCache* GeometryCache);

		/** Reads standard V1 tracks on the game thread and preserves virtual sampling for other track or codec types. */
		MLDEFORMERFRAMEWORKEDITOR_API bool ReadMeshData(UGeometryCacheTrack* Track, int32 SampleIndex, FGeometryCacheMeshData& OutMeshData);

		/** Releases compressed storage and cached track metadata. */
		MLDEFORMERFRAMEWORKEDITOR_API void Reset();

		/** Retained compressed capacity, excluding temporary oversized frames and track metadata. */
		uint32 GetAllocatedSize() const
		{
			return BufferCapacity;
		}

	private:
		struct FTrackChunks
		{
			TWeakObjectPtr<UGeometryCacheTrackStreamable> Track;
			uint64 Hash = 0;
			int32 NumSamples = 0;
			TArray<int32> ChunkIndices;
		};

		FTrackChunks& PrepareTrack(UGeometryCacheTrackStreamable* Track);

		TArray<FTrackChunks> Tracks;
		uint8* Buffer = nullptr;
		uint32 BufferCapacity = 0;
		uint32 MaxRetainedBufferBytes;
	};
}

