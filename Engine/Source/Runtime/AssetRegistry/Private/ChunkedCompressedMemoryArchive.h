// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Misc/CompressionFlags.h"
#include "Serialization/Archive.h"
#include "UObject/NameTypes.h"

/**
 * In-memory FArchive whose written bytes are partitioned into fixed-size
 * logical chunks. Every chunk except the one currently under the cursor is
 * held compressed (default Oodle); the active chunk is decompressed on demand
 * when the cursor lands inside it. The intent is to act as a low-footprint
 * scratch buffer for callers that need to write a large stream, optionally
 * seek back to patch placeholders, then drain the contents into a final
 * destination archive.
 *
 * Write-order invariant: writes form a non-decreasing prefix of the logical
 * stream. Serialize only extends TotalSize, and Seek is permitted only within
 * [0, TotalSize()] (forward seeks past TotalSize are forbidden and asserted in
 * Seek). The patch-placeholder pattern (seek-back, overwrite, seek-to-end) is
 * the only sanctioned form of cursor reverse motion. Together these guarantee
 * StoredChunks grows strictly contiguously and every non-tail chunk holds
 * exactly ChunkSize uncompressed bytes.
 *
 * Single-threaded. Not designed to be used concurrently from multiple threads.
 */
class FChunkedCompressedMemoryArchive : public FArchive
{
public:
	/**
	 * @param InChunkSizeBytes        Logical size of each chunk in bytes (clamped to a sane min/max).
	 * @param InCompressionFormat     Format passed to FCompression. Default NAME_Oodle.
	 * @param InCompressionFlags      Flags passed to FCompression.
	 */
	explicit FChunkedCompressedMemoryArchive(int64 InChunkSizeBytes,
	                                         FName InCompressionFormat = NAME_Oodle,
	                                         ECompressionFlags InCompressionFlags = COMPRESS_NoFlags);
	virtual ~FChunkedCompressedMemoryArchive();

	FChunkedCompressedMemoryArchive(const FChunkedCompressedMemoryArchive&) = delete;
	FChunkedCompressedMemoryArchive& operator=(const FChunkedCompressedMemoryArchive&) = delete;

	// FArchive overrides.
	virtual void    Serialize(void* V, int64 Length) override;
	virtual int64   Tell() override;
	virtual int64   TotalSize() override;
	virtual void    Seek(int64 InPos) override;
	virtual FString GetArchiveName() const override;

	/**
	 * Stream uncompressed bytes [SrcOffset, SrcOffset + NumBytes) to Dest,
	 * decompressing chunk-by-chunk so this archive's peak resident memory stays
	 * bounded by one chunk. Does not change this archive's logical cursor.
	 */
	void CopyToArchive(FArchive& Dest, int64 SrcOffset, int64 NumBytes);

	int64 GetChunkSizeBytes() const;
	int32 GetNumChunks() const;

	/**
	 * Total bytes currently held in RAM by the archive: compressed bytes for inactive
	 * chunks (or raw bytes for chunks that did not compress), plus the uncompressed
	 * ActiveChunkBuffer for the chunk under the cursor. Includes the active chunk's
	 * stored compressed copy as well, since it stays allocated while the chunk is active.
	 */
	int64 GetResidentFootprintBytes() const;

private:
	struct FStoredChunk
	{
		TArray<uint8> Bytes;
		bool bCompressed = false;
	};

	void  EnsureActiveChunk(int32 ChunkIdx);
	void  FlushActiveChunkIfDirty();
	int32 ChunkIndexOf(int64 LogicalOffset) const;
	int64 OffsetWithinChunk(int64 LogicalOffset) const;
	int64 UncompressedSizeOfChunk(int32 ChunkIdx) const;

	int64             ChunkSize = 0;
	FName             CompressionFormat;
	ECompressionFlags CompressionFlags = COMPRESS_NoFlags;

	TArray<FStoredChunk> StoredChunks;
	TArray<uint8>        ActiveChunkBuffer;
	int32                ActiveChunkIndex = INDEX_NONE;
	bool                 bActiveDirty = false;
	int64                LogicalSize = 0;
	int64                LogicalPos = 0;
};


///////////////////////////////////////////////////////
// Inline implementations
///////////////////////////////////////////////////////


inline int64 FChunkedCompressedMemoryArchive::Tell()
{
	return LogicalPos;
}

inline int64 FChunkedCompressedMemoryArchive::TotalSize()
{
	return LogicalSize;
}

inline int64 FChunkedCompressedMemoryArchive::GetChunkSizeBytes() const
{
	return ChunkSize;
}

inline int32 FChunkedCompressedMemoryArchive::GetNumChunks() const
{
	return StoredChunks.Num();
}

inline int32 FChunkedCompressedMemoryArchive::ChunkIndexOf(int64 LogicalOffset) const
{
	return static_cast<int32>(LogicalOffset / ChunkSize);
}

inline int64 FChunkedCompressedMemoryArchive::OffsetWithinChunk(int64 LogicalOffset) const
{
	return LogicalOffset % ChunkSize;
}
