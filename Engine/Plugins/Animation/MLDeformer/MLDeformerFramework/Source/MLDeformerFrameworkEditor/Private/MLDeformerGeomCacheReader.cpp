// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MLDeformerGeomCacheReader.h"
#include "Async/AsyncFileHandle.h"
#include "CoreGlobals.h"
#include "GeometryCache.h"
#include "GeometryCacheCodecV1.h"
#include "GeometryCacheMeshData.h"
#include "GeometryCacheTrack.h"
#include "GeometryCacheTrackStreamable.h"
#include "HAL/IConsoleManager.h"
#include "HAL/UnrealMemory.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "Misc/EngineVersionComparison.h"
#include "Misc/ScopeExit.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Serialization/BulkData.h"
#include "Templates/UniquePtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::MLDeformer
{
	static TAutoConsoleVariable<bool> CVarUseGeometryCacheReader(
		TEXT("MLDeformer.UseGeometryCacheReader"),
		true,
		TEXT("Use bounded private compressed storage for synchronous ML Deformer geometry sampling."));

	FMLDeformerGeomCacheReader::FMLDeformerGeomCacheReader(uint32 InMaxRetainedBufferBytes)
		: MaxRetainedBufferBytes(InMaxRetainedBufferBytes)
	{
	}

	FMLDeformerGeomCacheReader::FMLDeformerGeomCacheReader(const FMLDeformerGeomCacheReader& Other)
		: Tracks(Other.Tracks)
		, MaxRetainedBufferBytes(Other.MaxRetainedBufferBytes)
	{
	}

	FMLDeformerGeomCacheReader& FMLDeformerGeomCacheReader::operator=(const FMLDeformerGeomCacheReader& Other)
	{
		if (this != &Other)
		{
			Reset();
			Tracks = Other.Tracks;
			MaxRetainedBufferBytes = Other.MaxRetainedBufferBytes;
		}
		return *this;
	}

	FMLDeformerGeomCacheReader::~FMLDeformerGeomCacheReader()
	{
		Reset();
	}

	void FMLDeformerGeomCacheReader::Reset()
	{
		FMemory::Free(Buffer);
		Buffer = nullptr;
		BufferCapacity = 0;
		Tracks.Reset();
	}

	void FMLDeformerGeomCacheReader::Init(UGeometryCache* GeometryCache)
	{
		check(IsInGameThread());
		Reset();
		if (!GeometryCache)
		{
			return;
		}
		Tracks.Reserve(GeometryCache->Tracks.Num());
		for (UGeometryCacheTrack* Track : GeometryCache->Tracks)
		{
			UGeometryCacheTrackStreamable* StreamableTrack = ExactCast<UGeometryCacheTrackStreamable>(Track);
			if (StreamableTrack && ExactCast<UGeometryCacheCodecV1>(StreamableTrack->Codec.Get()))
			{
				PrepareTrack(StreamableTrack);
			}
		}
	}

	FMLDeformerGeomCacheReader::FTrackChunks& FMLDeformerGeomCacheReader::PrepareTrack(UGeometryCacheTrackStreamable* Track)
	{
		check(Track);
		FTrackChunks* TrackChunks = Tracks.FindByPredicate([Track](const FTrackChunks& Entry)
		{
			return Entry.Track.Get() == Track;
		});
		const uint64 Hash = Track->GetHash();
		if (TrackChunks && TrackChunks->Hash == Hash)
		{
			return *TrackChunks;
		}
		if (!TrackChunks)
		{
			TrackChunks = &Tracks.AddDefaulted_GetRef();
			TrackChunks->Track = Track;
		}
		TrackChunks->Hash = Hash;
		TrackChunks->ChunkIndices.Reset();
		Track->GetChunksForTimeRange(0.0f, Track->GetDuration(), true, TrackChunks->ChunkIndices);
		TrackChunks->NumSamples = TrackChunks->ChunkIndices.IsEmpty() ? 0 :
			static_cast<int32>(Track->FindSampleIndexFromTime(Track->GetMaxSampleTime(), false)) + 1;
		return *TrackChunks;
	}

	bool FMLDeformerGeomCacheReader::ReadMeshData(UGeometryCacheTrack* Track, int32 SampleIndex, FGeometryCacheMeshData& OutMeshData)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(MLDeformer_ReadGeometrySample);
		check(IsInGameThread());
		if (!Track)
		{
			return false;
		}
		UGeometryCacheTrackStreamable* StreamableTrack = ExactCast<UGeometryCacheTrackStreamable>(Track);
		UGeometryCacheCodecV1* Codec = StreamableTrack ? ExactCast<UGeometryCacheCodecV1>(StreamableTrack->Codec.Get()) : nullptr;
		if (!CVarUseGeometryCacheReader.GetValueOnGameThread() || !StreamableTrack || !Codec)
		{
			return Track->GetMeshDataAtSampleIndex(SampleIndex, OutMeshData);
		}
		const FTrackChunks& TrackChunks = PrepareTrack(StreamableTrack);
		if (SampleIndex < 0 || SampleIndex >= TrackChunks.NumSamples || !TrackChunks.ChunkIndices.IsValidIndex(SampleIndex))
		{
			return false;
		}
		FStreamedGeometryCacheChunk& Chunk = StreamableTrack->GetChunk(TrackChunks.ChunkIndices[SampleIndex]);
		if (Chunk.FirstFrame != static_cast<float>(SampleIndex) || Chunk.LastFrame != static_cast<float>(SampleIndex) ||
			Chunk.DataSize <= 0 || Chunk.BulkData.GetBulkDataSize() != Chunk.DataSize)
		{
			return false;
		}

		const uint32 RequiredBytes = static_cast<uint32>(Chunk.DataSize);
		const bool bTemporaryBuffer = RequiredBytes > MaxRetainedBufferBytes;
		uint8* ReadBuffer = nullptr;
		if (bTemporaryBuffer)
		{
			ReadBuffer = static_cast<uint8*>(FMemory::Malloc(RequiredBytes));
		}
		else
		{
			if (RequiredBytes > BufferCapacity)
			{
				const uint64 GrownCapacity = FMath::Max<uint64>(RequiredBytes, static_cast<uint64>(BufferCapacity) + BufferCapacity / 2);
				const uint32 NewCapacity = static_cast<uint32>(FMath::Min<uint64>(GrownCapacity, MaxRetainedBufferBytes));
				void* NewBuffer = FMemory::Realloc(Buffer, NewCapacity);
				if (!NewBuffer)
				{
					return false;
				}
				Buffer = static_cast<uint8*>(NewBuffer);
				BufferCapacity = NewCapacity;
			}
			ReadBuffer = Buffer;
		}
		if (!ReadBuffer)
		{
			return false;
		}
		ON_SCOPE_EXIT
		{
			if (bTemporaryBuffer)
			{
				FMemory::Free(ReadBuffer);
			}
		};

		if (Chunk.BulkData.IsBulkDataLoaded())
		{
			const void* BulkBuffer = Chunk.BulkData.LockReadOnly();
			ON_SCOPE_EXIT
			{
				Chunk.BulkData.Unlock();
			};
			if (!BulkBuffer)
			{
				return false;
			}
			FMemory::Memcpy(ReadBuffer, BulkBuffer, RequiredBytes);
		}
		else
		{
			if (!Chunk.BulkData.CanLoadFromDisk() || Chunk.BulkData.IsStoredCompressedOnDisk())
			{
				return false;
			}
#if UE_VERSION_OLDER_THAN(6, 0, 0)
			FBulkDataIORequestCallBack* CompletionCallback = nullptr;
#else
			FBulkDataIoCompletionCallback* CompletionCallback = nullptr;
#endif
			TUniquePtr<IBulkDataIORequest> ReadRequest(Chunk.BulkData.CreateStreamingRequest(AIOP_BelowNormal, CompletionCallback, ReadBuffer));
			IBulkDataIORequest* Request = ReadRequest.Get();
			if (!Request)
			{
				return false;
			}
			if (!Request->WaitCompletion() || Request->GetReadResults() != ReadBuffer || Request->GetSize() != Chunk.DataSize)
			{
				return false;
			}
		}

		return Codec->DecodeBuffer(ReadBuffer, RequiredBytes, OutMeshData);
	}
}

