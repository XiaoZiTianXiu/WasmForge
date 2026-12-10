// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChunkedCompressedMemoryArchive.h"

#include "HAL/UnrealMemory.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AssertionMacros.h"
#include "Misc/Compression.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetRegistry::ChunkedArchivePrivate
{
	constexpr int64 MinChunkSizeBytes = 4 * 1024;
	constexpr int64 MaxChunkSizeBytes = 64 * 1024 * 1024;

	static int64 ClampChunkSize(int64 InChunkSize)
	{
		return FMath::Clamp<int64>(InChunkSize, MinChunkSizeBytes, MaxChunkSizeBytes);
	}
}

FChunkedCompressedMemoryArchive::FChunkedCompressedMemoryArchive(int64 InChunkSizeBytes,
                                                                  FName InCompressionFormat,
                                                                  ECompressionFlags InCompressionFlags)
	: ChunkSize(UE::AssetRegistry::ChunkedArchivePrivate::ClampChunkSize(InChunkSizeBytes))
	, CompressionFormat(InCompressionFormat)
	, CompressionFlags(InCompressionFlags)
{
	this->SetIsSaving(true);
}

FChunkedCompressedMemoryArchive::~FChunkedCompressedMemoryArchive() = default;

FString FChunkedCompressedMemoryArchive::GetArchiveName() const
{
	return TEXT("FChunkedCompressedMemoryArchive");
}

void FChunkedCompressedMemoryArchive::Seek(int64 InPos)
{
	checkf(InPos >= 0 && InPos <= LogicalSize,
		TEXT("FChunkedCompressedMemoryArchive::Seek(%lld) outside [0, %lld]"),
		InPos, LogicalSize);
	LogicalPos = InPos;
}

int64 FChunkedCompressedMemoryArchive::UncompressedSizeOfChunk(int32 ChunkIdx) const
{
	checkf(ChunkIdx >= 0 && ChunkIdx < StoredChunks.Num(),
		TEXT("ChunkIdx %d not in [0, %d)"), ChunkIdx, StoredChunks.Num());
	const int32 LastIdx = StoredChunks.Num() - 1;
	if (ChunkIdx < LastIdx)
	{
		return ChunkSize;
	}
	const int64 Tail = LogicalSize - static_cast<int64>(LastIdx) * ChunkSize;
	return FMath::Max<int64>(Tail, 0);
}

void FChunkedCompressedMemoryArchive::FlushActiveChunkIfDirty()
{
	if (!bActiveDirty || ActiveChunkIndex == INDEX_NONE)
	{
		return;
	}

	FStoredChunk& Slot = StoredChunks[ActiveChunkIndex];
	const int64 UncompressedLen = ActiveChunkBuffer.Num();

	if (UncompressedLen == 0)
	{
		Slot.Bytes.Reset();
		Slot.bCompressed = false;
		bActiveDirty = false;
		return;
	}

	int64 BoundSize = 0;
	const bool bCanBound = FCompression::CompressMemoryBound(CompressionFormat, BoundSize, UncompressedLen, 0);
	if (!bCanBound || BoundSize <= 0)
	{
		Slot.Bytes = ActiveChunkBuffer;
		Slot.bCompressed = false;
		bActiveDirty = false;
		return;
	}

	TArray<uint8> CompressedScratch;
	CompressedScratch.SetNumUninitialized(IntCastChecked<int32>(BoundSize));
	int64 CompressedSize = BoundSize;
	const bool bOk = FCompression::CompressMemory(CompressionFormat,
	                                              CompressedScratch.GetData(), CompressedSize,
	                                              ActiveChunkBuffer.GetData(), UncompressedLen,
	                                              CompressionFlags, 0);
	if (!bOk || CompressedSize >= UncompressedLen)
	{
		Slot.Bytes = ActiveChunkBuffer;
		Slot.bCompressed = false;
	}
	else
	{
		CompressedScratch.SetNum(IntCastChecked<int32>(CompressedSize), EAllowShrinking::Yes);
		Slot.Bytes = MoveTemp(CompressedScratch);
		Slot.bCompressed = true;
	}
	bActiveDirty = false;
}

void FChunkedCompressedMemoryArchive::EnsureActiveChunk(int32 ChunkIdx)
{
	if (ChunkIdx == ActiveChunkIndex)
	{
		return;
	}

	FlushActiveChunkIfDirty();

	if (ChunkIdx >= StoredChunks.Num())
	{
		// Growing into a brand new chunk slot. The chunk we are leaving (if any) is
		// being demoted from tail to non-tail, so it must already hold exactly ChunkSize
		// bytes, otherwise UncompressedSizeOfChunk and downstream offset math break.
		checkf(ChunkIdx == StoredChunks.Num(),
			TEXT("Chunk %d requested but only %d chunks allocated. Most likely cause: a ")
			TEXT("Seek(N) where N > TotalSize() followed by a write. Audit the most ")
			TEXT("recent Seek call on this archive - Seek must always land within ")
			TEXT("[0, TotalSize()]."),
			ChunkIdx, StoredChunks.Num());
		checkf(ActiveChunkIndex == INDEX_NONE
			|| static_cast<int64>(ActiveChunkBuffer.Num()) == ChunkSize,
			TEXT("Internal bookkeeping error: growing into chunk %d while previous chunk %d ")
			TEXT("holds only %d/%lld bytes (only the tail chunk may be partial)."),
			ChunkIdx, ActiveChunkIndex, ActiveChunkBuffer.Num(), ChunkSize);
		StoredChunks.AddDefaulted();
		ActiveChunkBuffer.Reset();
		ActiveChunkIndex = ChunkIdx;
		bActiveDirty = false;
		return;
	}

	const FStoredChunk& Slot = StoredChunks[ChunkIdx];
	const int64 UncompLen = UncompressedSizeOfChunk(ChunkIdx);
	ActiveChunkBuffer.Reset();
	ActiveChunkBuffer.SetNumUninitialized(IntCastChecked<int32>(UncompLen));

	if (UncompLen > 0)
	{
		if (Slot.bCompressed)
		{
			const bool bOk = FCompression::UncompressMemory(CompressionFormat,
			                                                ActiveChunkBuffer.GetData(), UncompLen,
			                                                Slot.Bytes.GetData(), Slot.Bytes.Num(),
			                                                CompressionFlags, 0);
			checkf(bOk, TEXT("FChunkedCompressedMemoryArchive: failed to decompress chunk %d (compressed=%lld, uncompressed=%lld)"),
				ChunkIdx, static_cast<int64>(Slot.Bytes.Num()), UncompLen);
		}
		else
		{
			checkf(static_cast<int64>(Slot.Bytes.Num()) == UncompLen,
				TEXT("Raw chunk size mismatch (chunk=%d, stored=%lld, expected=%lld)"),
				ChunkIdx, static_cast<int64>(Slot.Bytes.Num()), UncompLen);
			FMemory::Memcpy(ActiveChunkBuffer.GetData(), Slot.Bytes.GetData(), UncompLen);
		}
	}

	ActiveChunkIndex = ChunkIdx;
	bActiveDirty = false;
}

void FChunkedCompressedMemoryArchive::Serialize(void* V, int64 Length)
{
	if (Length <= 0)
	{
		return;
	}

	if (IsLoading())
	{
		if (LogicalPos + Length > LogicalSize)
		{
			SetError();
			return;
		}
		uint8* DstCursor = static_cast<uint8*>(V);
		int64 Remaining = Length;
		while (Remaining > 0)
		{
			const int32 ChunkIdx = ChunkIndexOf(LogicalPos);
			const int64 OffsetInChunk = OffsetWithinChunk(LogicalPos);
			EnsureActiveChunk(ChunkIdx);
			const int64 BytesAvail = static_cast<int64>(ActiveChunkBuffer.Num()) - OffsetInChunk;
			const int64 BytesThisStep = FMath::Min(Remaining, BytesAvail);
			FMemory::Memcpy(DstCursor, ActiveChunkBuffer.GetData() + OffsetInChunk, BytesThisStep);
			LogicalPos += BytesThisStep;
			DstCursor += BytesThisStep;
			Remaining -= BytesThisStep;
		}
		return;
	}

	const uint8* SrcCursor = static_cast<const uint8*>(V);
	int64 Remaining = Length;
	while (Remaining > 0)
	{
		const int32 ChunkIdx = ChunkIndexOf(LogicalPos);
		const int64 OffsetInChunk = OffsetWithinChunk(LogicalPos);
		EnsureActiveChunk(ChunkIdx);

		const int64 SpaceLeftInChunk = ChunkSize - OffsetInChunk;
		const int64 BytesThisStep = FMath::Min(Remaining, SpaceLeftInChunk);
		const int64 RequiredFill = OffsetInChunk + BytesThisStep;
		if (static_cast<int64>(ActiveChunkBuffer.Num()) < RequiredFill)
		{
			ActiveChunkBuffer.SetNumUninitialized(IntCastChecked<int32>(RequiredFill));
		}
		FMemory::Memcpy(ActiveChunkBuffer.GetData() + OffsetInChunk, SrcCursor, BytesThisStep);
		bActiveDirty = true;

		LogicalPos += BytesThisStep;
		LogicalSize = FMath::Max(LogicalSize, LogicalPos);
		SrcCursor += BytesThisStep;
		Remaining -= BytesThisStep;
	}
}

void FChunkedCompressedMemoryArchive::CopyToArchive(FArchive& Dest, int64 SrcOffset, int64 NumBytes)
{
	if (NumBytes <= 0)
	{
		return;
	}
	checkf(SrcOffset >= 0 && SrcOffset + NumBytes <= LogicalSize,
		TEXT("FChunkedCompressedMemoryArchive::CopyToArchive out of range: [%lld, %lld) not in [0, %lld]"),
		SrcOffset, SrcOffset + NumBytes, LogicalSize);

	const int64 SavedPos = LogicalPos;
	LogicalPos = SrcOffset;
	int64 Remaining = NumBytes;

	while (Remaining > 0)
	{
		const int32 ChunkIdx = ChunkIndexOf(LogicalPos);
		const int64 OffsetInChunk = OffsetWithinChunk(LogicalPos);
		EnsureActiveChunk(ChunkIdx);
		const int64 BytesAvail = static_cast<int64>(ActiveChunkBuffer.Num()) - OffsetInChunk;
		check(BytesAvail > 0);
		const int64 BytesThisStep = FMath::Min(Remaining, BytesAvail);
		Dest.Serialize(ActiveChunkBuffer.GetData() + OffsetInChunk, BytesThisStep);
		LogicalPos += BytesThisStep;
		Remaining -= BytesThisStep;
	}

	LogicalPos = SavedPos;
}

int64 FChunkedCompressedMemoryArchive::GetResidentFootprintBytes() const
{
	int64 Total = 0;
	for (const FStoredChunk& Slot : StoredChunks)
	{
		Total += Slot.Bytes.GetAllocatedSize();
	}
	Total += ActiveChunkBuffer.GetAllocatedSize();
	return Total;
}
