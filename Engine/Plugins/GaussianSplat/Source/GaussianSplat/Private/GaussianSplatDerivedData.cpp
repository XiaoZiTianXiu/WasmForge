// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GaussianSplatDerivedData.h"

#if WITH_EDITORONLY_DATA

#include "GaussianSplatCommon.h"
#include "DerivedDataCache.h"
#include "DerivedDataCacheRecord.h"
#include "DerivedDataRequestOwner.h"
#include "DerivedDataValueId.h"
#include "HAL/PlatformTime.h"
#include "Logging/LogMacros.h"
#include "Memory/CompositeBuffer.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

using namespace UE::DerivedData;

namespace GaussianSplat::DerivedData
{
namespace
{
	constexpr uint32 ManifestMagic = 0x47534348;
	constexpr uint32 ManifestVersion = 1;
	constexpr uint64 MaxManifestSizeInBytes = 16ull * 1024 * 1024;
	constexpr uint64 ManifestHeaderSize = 148;
	constexpr uint64 RangeSize = 4 * sizeof(uint32);
	constexpr uint64 ChunkDescriptorSize = RangeSize + sizeof(FIoHash);
	const FValueId ManifestId = FValueId::FromName(TEXT("Manifest"));
	const FValueId ChunkId = FValueId::FromName(TEXT("Chunk"));

	uint64 GetSplatStride(int32 SHDegree)
	{
		return uint64(4 + GaussianSplatCommon::GetSHDimension(SHDegree)) * sizeof(uint32);
	}

	uint64 GetChunkSize(const FChunk& Chunk, uint64 SplatStride)
	{
		return uint64(Chunk.Range.ClusterCount) * sizeof(FGaussianSplatCluster) + uint64(Chunk.Range.SplatCount) * SplatStride;
	}

	uint64 GetManifestSize(const FManifest& Manifest)
	{
		return ManifestHeaderSize + uint64(Manifest.Levels.Num()) * RangeSize + uint64(Manifest.Chunks.Num()) * ChunkDescriptorSize;
	}

	void SerializeRange(FArchive& Ar, FGaussianSplatFormat::FDataRange& Range)
	{
		Ar << Range.ClusterOffset << Range.ClusterCount << Range.SplatOffset << Range.SplatCount;
	}

	void SerializeMetadata(FArchive& Ar, FGaussianSplatFormatQuantized& Format)
	{
		Ar << Format.SHDegree;
		Ar << Format.PositionScaleBias[0] << Format.PositionScaleBias[1];
		Ar << Format.ScaleScaleBias[0] << Format.ScaleScaleBias[1];
		Ar << Format.ColorScaleBias[0] << Format.ColorScaleBias[1];
		Ar << Format.SHScaleBias[0] << Format.SHScaleBias[1];
	}

	void CopyMetadata(const FGaussianSplatFormatQuantized& Source, FGaussianSplatFormatQuantized& Dest)
	{
		Dest.SHDegree = Source.SHDegree;
		for (int32 Index = 0; Index < 2; ++Index)
		{
			Dest.PositionScaleBias[Index] = Source.PositionScaleBias[Index];
			Dest.ScaleScaleBias[Index] = Source.ScaleScaleBias[Index];
			Dest.ColorScaleBias[Index] = Source.ColorScaleBias[Index];
			Dest.SHScaleBias[Index] = Source.SHScaleBias[Index];
		}
	}

	bool SerializeManifest(FArchive& Ar, FManifest& Manifest)
	{
		uint32 Magic = ManifestMagic;
		uint32 Version = ManifestVersion;
		Ar << Magic << Version;
		if (Ar.IsError() || Magic != ManifestMagic || Version != ManifestVersion)
		{
			return false;
		}

		Ar << Manifest.NumSplats << Manifest.NumClusters << Manifest.ChunkSizeInBytes;
		SerializeMetadata(Ar, Manifest.Metadata);
		int32 NumLevels = Manifest.Levels.Num();
		int32 NumChunks = Manifest.Chunks.Num();
		Ar << NumLevels << NumChunks;
		if (Ar.IsError() || NumLevels < 0 || NumChunks < 0)
		{
			return false;
		}

		if (Ar.IsLoading())
		{
			const uint64 ExpectedSize = ManifestHeaderSize + uint64(NumLevels) * RangeSize + uint64(NumChunks) * ChunkDescriptorSize;
			if (ExpectedSize != uint64(Ar.TotalSize()) || ExpectedSize > MaxManifestSizeInBytes)
			{
				return false;
			}

			Manifest.Levels.SetNum(NumLevels);
			Manifest.Chunks.SetNum(NumChunks);
		}

		for (FGaussianSplatFormat::FDataRange& Level : Manifest.Levels)
		{
			SerializeRange(Ar, Level);
		}
		for (FChunk& Chunk : Manifest.Chunks)
		{
			SerializeRange(Ar, Chunk.Range);
			Ar << Chunk.Hash;
		}
		return !Ar.IsError();
	}

	bool ValidateManifest(const FManifest& Manifest, uint64 ChunkSizeInBytes)
	{
		if (ChunkSizeInBytes == 0 || ChunkSizeInBytes > DefaultChunkSizeInBytes || Manifest.ChunkSizeInBytes != ChunkSizeInBytes
			|| Manifest.NumSplats > MAX_int32 || Manifest.NumClusters > MAX_int32
			|| Manifest.Metadata.SHDegree < 0 || Manifest.Metadata.SHDegree > GaussianSplatCommon::MaxSupportedSHDegree
			|| GetManifestSize(Manifest) > FMath::Min(ChunkSizeInBytes, MaxManifestSizeInBytes))
		{
			return false;
		}

		const uint64 SplatStride = GetSplatStride(Manifest.Metadata.SHDegree);
		if (Manifest.NumSplats * (SplatStride / sizeof(uint32)) > MAX_int32)
		{
			return false;
		}

		for (int32 Index = 0; Index < 2; ++Index)
		{
			// Degree zero has no higher-order SH coefficients; the quantizer may leave their unused scale non-finite.
			if (Manifest.Metadata.PositionScaleBias[Index].ContainsNaN() || Manifest.Metadata.ScaleScaleBias[Index].ContainsNaN()
				|| Manifest.Metadata.ColorScaleBias[Index].ContainsNaN()
				|| (Manifest.Metadata.SHDegree > 0 && Manifest.Metadata.SHScaleBias[Index].ContainsNaN()))
			{
				return false;
			}
		}

		uint64 ClusterEnd = 0;
		uint64 SplatEnd = 0;
		for (const FChunk& Chunk : Manifest.Chunks)
		{
			if (Chunk.Range.ClusterOffset != ClusterEnd || Chunk.Range.SplatOffset != SplatEnd
				|| Chunk.Range.ClusterCount == 0 || Chunk.Range.SplatCount == 0 || GetChunkSize(Chunk, SplatStride) > ChunkSizeInBytes)
			{
				return false;
			}

			ClusterEnd += Chunk.Range.ClusterCount;
			SplatEnd += Chunk.Range.SplatCount;
		}
		if (ClusterEnd != Manifest.NumClusters || SplatEnd != Manifest.NumSplats)
		{
			return false;
		}

		// Logical LODs may be stored in either physical order.
		const bool bCoarseFirst = Manifest.Levels.Num() > 1 && Manifest.Levels[0].SplatOffset > Manifest.Levels.Last().SplatOffset;
		ClusterEnd = 0;
		SplatEnd = 0;
		for (int32 Index = 0; Index < Manifest.Levels.Num(); ++Index)
		{
			const int32 LevelIndex = bCoarseFirst ? Manifest.Levels.Num() - 1 - Index : Index;
			const FGaussianSplatFormat::FDataRange& Level = Manifest.Levels[LevelIndex];
			if (Level.ClusterOffset != ClusterEnd || Level.SplatOffset != SplatEnd || Level.ClusterCount == 0 || Level.SplatCount == 0)
			{
				return false;
			}

			ClusterEnd += Level.ClusterCount;
			SplatEnd += Level.SplatCount;
		}
		return ClusterEnd == Manifest.NumClusters && SplatEnd == Manifest.NumSplats;
	}

	FCacheKey GetRecordKey(const FString& DerivedDataKey, uint64 ChunkSizeInBytes)
	{
		return ConvertLegacyCacheKey(DerivedDataKey + FString::Printf(TEXT("_ChunkRecord%u_%llu"), ManifestVersion, ChunkSizeInBytes));
	}
}

bool BuildManifest(const FGaussianSplatFormatQuantized& Format, uint64 ChunkSizeInBytes, FManifest& OutManifest)
{
	if (Format.NumSplats < 0 || Format.SHDegree < 0 || Format.SHDegree > GaussianSplatCommon::MaxSupportedSHDegree
		|| ChunkSizeInBytes == 0 || ChunkSizeInBytes > DefaultChunkSizeInBytes)
	{
		return false;
	}

	const uint64 SplatStride = GetSplatStride(Format.SHDegree);
	if (uint64(Format.Data.Num()) * sizeof(uint32) != uint64(Format.NumSplats) * SplatStride)
	{
		return false;
	}

	FManifest Manifest;
	Manifest.NumSplats = uint64(Format.NumSplats);
	Manifest.NumClusters = uint64(Format.Clusters.Num());
	Manifest.ChunkSizeInBytes = ChunkSizeInBytes;
	CopyMetadata(Format, Manifest.Metadata);
	if (Format.NumSplats > 0 && !Format.BuildLevelTable(Manifest.Levels))
	{
		return false;
	}

	uint64 CurrentChunkSize = 0;
	for (int32 Index = 0; Index < Format.Clusters.Num(); ++Index)
	{
		const FGaussianSplatCluster& Cluster = Format.Clusters[Index];
		const uint64 ClusterSize = sizeof(FGaussianSplatCluster) + uint64(Cluster.SplatCount) * SplatStride;
		if (ClusterSize > ChunkSizeInBytes)
		{
			return false;
		}

		if (Manifest.Chunks.IsEmpty() || CurrentChunkSize + ClusterSize > ChunkSizeInBytes)
		{
			FChunk& Chunk = Manifest.Chunks.AddDefaulted_GetRef();
			Chunk.Range.ClusterOffset = uint32(Index);
			Chunk.Range.SplatOffset = Cluster.SplatOffset;
			CurrentChunkSize = 0;
			if (GetManifestSize(Manifest) > FMath::Min(ChunkSizeInBytes, MaxManifestSizeInBytes))
			{
				return false;
			}
		}

		FChunk& Chunk = Manifest.Chunks.Last();
		++Chunk.Range.ClusterCount;
		Chunk.Range.SplatCount += Cluster.SplatCount;
		CurrentChunkSize += ClusterSize;
	}

	if (!ValidateManifest(Manifest, ChunkSizeInBytes))
	{
		return false;
	}

	OutManifest = MoveTemp(Manifest);
	return true;
}

bool WriteCache(
	ICache& Cache,
	const FString& DerivedDataKey,
	const FString& Name,
	const FGaussianSplatFormatQuantized& Format,
	uint64 ChunkSizeInBytes
)
{
	// Compression occurs on the caller, but writes are asynchronous
	const double StartTime = FPlatformTime::Seconds();
	FManifest Manifest;
	if (!BuildManifest(Format, ChunkSizeInBytes, Manifest))
	{
		return false;
	}

	const uint64 SplatStride = GetSplatStride(Format.SHDegree);
	const uint64 ElementsPerSplat = SplatStride / sizeof(uint32);
	FCacheRecordBuilder RecordBuilder(GetRecordKey(DerivedDataKey, ChunkSizeInBytes));
	for (int32 Index = 0; Index < Manifest.Chunks.Num(); ++Index)
	{
		FChunk& Chunk = Manifest.Chunks[Index];
		const FGaussianSplatFormat::FDataRange& Range = Chunk.Range;
		const FSharedBuffer ClusterData = FSharedBuffer::MakeView(Format.Clusters.GetData() + Range.ClusterOffset, uint64(Range.ClusterCount) * sizeof(FGaussianSplatCluster));
		const FSharedBuffer SplatData = FSharedBuffer::MakeView(Format.Data.GetData() + uint64(Range.SplatOffset) * ElementsPerSplat, uint64(Range.SplatCount) * SplatStride);
		const FValue Value = FValue::Compress(FCompositeBuffer(ClusterData, SplatData));

		Chunk.Hash = Value.GetRawHash();
		if (!Value.HasData())
		{
			return false;
		}

		RecordBuilder.AddValue(ChunkId.MakeIndexed(Index), Value);
	}

	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	if (!SerializeManifest(Writer, Manifest) || uint64(Writer.Tell()) != GetManifestSize(Manifest))
	{
		return false;
	}

	const FValue ManifestValue = FValue::Compress(MakeSharedBufferFromArray(MoveTemp(Bytes)));
	if (!ManifestValue.HasData())
	{
		return false;
	}

	RecordBuilder.AddValue(ManifestId, ManifestValue);

	const uint64 PayloadSizeInBytes = Manifest.NumClusters * sizeof(FGaussianSplatCluster) + Manifest.NumSplats * SplatStride;
	auto OnComplete = [Name, NumChunks = Manifest.Chunks.Num(), PayloadSizeInBytes, StartTime](FCachePutResponse&& Response)
	{
		if (Response.Status == EStatus::Canceled)
		{
			return;
		}

		if (Response.Status != EStatus::Ok)
		{
			UE_LOGF(LogGaussianSplat, Warning, "Cannot write derived-data cache for Gaussian Splat '%ls'. Record write failed.", *Name);
			return;
		}

		UE_LOGF(LogGaussianSplat, Verbose, "Stored '%ls' in DDC in %.3f sec (%d chunks, %.2f MiB uncompressed).",
			*Name, FPlatformTime::Seconds() - StartTime, NumChunks, double(PayloadSizeInBytes) / (1024.0 * 1024.0));
	};

	const FCachePutRequest Request = { UE::FSharedString(Name), RecordBuilder.Build(), ECachePolicy::Default | ECachePolicy::SkipData };
	FRequestOwner Owner(EPriority::Normal);
	Cache.Put(MakeArrayView(&Request, 1), Owner, MoveTemp(OnComplete));
	Owner.KeepAlive();
	return true;
}

bool ReadCache(
	ICache& Cache,
	const FString& DerivedDataKey,
	const FString& Name,
	uint64 ChunkSizeInBytes,
	FGaussianSplatFormatQuantized& OutFormat
)
{
	// Reads are synchronous
	const double StartTime = FPlatformTime::Seconds();
	const FCacheGetRequest Request = { UE::FSharedString(Name), GetRecordKey(DerivedDataKey, ChunkSizeInBytes) };
	FOptionalCacheRecord Record;
	FRequestOwner Owner(EPriority::Blocking);
	Cache.Get(MakeArrayView(&Request, 1), Owner, [&Record](FCacheGetResponse&& Response)
	{
		if (Response.Status == EStatus::Ok)
		{
			Record = MoveTemp(Response.Record);
		}
	});
	Owner.Wait();
	if (!Record)
	{
		return false;
	}

	FManifest Manifest;
	{
		const FValueWithId& Value = Record.Get().GetValue(ManifestId);
		if (!Value.HasData() || Value.GetRawSize() < ManifestHeaderSize || Value.GetRawSize() > FMath::Min(ChunkSizeInBytes, MaxManifestSizeInBytes))
		{
			return false;
		}

		TArray<uint8> Bytes;
		Bytes.SetNumUninitialized(int32(Value.GetRawSize()));
		if (!Value.GetData().TryDecompressTo(MakeMemoryView(Bytes)) || FIoHash::HashBuffer(MakeMemoryView(Bytes)) != Value.GetRawHash())
		{
			return false;
		}

		FMemoryReader Reader(Bytes);
		if (!SerializeManifest(Reader, Manifest) || !ValidateManifest(Manifest, ChunkSizeInBytes))
		{
			return false;
		}
	}

	if (Record.Get().GetValues().Num() != Manifest.Chunks.Num() + 1)
	{
		return false;
	}

	FGaussianSplatFormatQuantized Format;
	CopyMetadata(Manifest.Metadata, Format);
	Format.NumSplats = int32(Manifest.NumSplats);
	const uint64 SplatStride = GetSplatStride(Format.SHDegree);
	const uint64 ElementsPerSplat = SplatStride / sizeof(uint32);
	Format.Clusters.SetNumUninitialized(int32(Manifest.NumClusters));
	Format.Data.SetNumUninitialized(int32(Manifest.NumSplats * ElementsPerSplat));
	for (int32 Index = 0; Index < Manifest.Chunks.Num(); ++Index)
	{
		const FChunk& Chunk = Manifest.Chunks[Index];
		const FValueWithId& Value = Record.Get().GetValue(ChunkId.MakeIndexed(Index));
		if (!Value.HasData() || Value.GetRawHash() != Chunk.Hash || Value.GetRawSize() != GetChunkSize(Chunk, SplatStride))
		{
			return false;
		}

		FMutableMemoryView ClusterView(Format.Clusters.GetData() + Chunk.Range.ClusterOffset, uint64(Chunk.Range.ClusterCount) * sizeof(FGaussianSplatCluster));
		FMutableMemoryView SplatView(Format.Data.GetData() + uint64(Chunk.Range.SplatOffset) * ElementsPerSplat, uint64(Chunk.Range.SplatCount) * SplatStride);
		FCompressedBufferReader Reader;
		Reader.SetSource(Value.GetData());
		if (!Reader.TryDecompressTo(ClusterView) || !Reader.TryDecompressTo(SplatView, ClusterView.GetSize())
			|| FIoHash::HashBuffer(FCompositeBuffer(FSharedBuffer::MakeView(ClusterView), FSharedBuffer::MakeView(SplatView))) != Chunk.Hash)
		{
			return false;
		}
	}

	TArray<FGaussianSplatFormat::FDataRange> Levels;
	if (Format.NumSplats > 0 && !Format.BuildLevelTable(Levels))
	{
		return false;
	}

	if (Levels.Num() != Manifest.Levels.Num())
	{
		return false;
	}
	for (int32 Index = 0; Index < Levels.Num(); ++Index)
	{
		const FGaussianSplatFormat::FDataRange& Actual = Levels[Index];
		const FGaussianSplatFormat::FDataRange& Expected = Manifest.Levels[Index];
		if (Actual.ClusterOffset != Expected.ClusterOffset || Actual.ClusterCount != Expected.ClusterCount
			|| Actual.SplatOffset != Expected.SplatOffset || Actual.SplatCount != Expected.SplatCount)
		{
			return false;
		}
	}

	CopyMetadata(Format, OutFormat);
	OutFormat.NumSplats = Format.NumSplats;
	OutFormat.Clusters = MoveTemp(Format.Clusters);
	OutFormat.Data = MoveTemp(Format.Data);
	const uint64 PayloadSizeInBytes = Manifest.NumClusters * sizeof(FGaussianSplatCluster) + Manifest.NumSplats * SplatStride;
	UE_LOGF(LogGaussianSplat, Verbose, "Loaded '%ls' from DDC in %.3f sec (%d chunks, %.2f MiB uncompressed).",
		*Name, FPlatformTime::Seconds() - StartTime, Manifest.Chunks.Num(), double(PayloadSizeInBytes) / (1024.0 * 1024.0));
	return true;
}

}

#endif
