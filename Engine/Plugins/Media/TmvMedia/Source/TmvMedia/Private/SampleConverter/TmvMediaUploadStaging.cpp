// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SampleConverter/TmvMediaUploadStaging.h"

#include "DynamicRHI.h"
#include "HAL/UnrealMemory.h"
#include "RHICommandList.h"
#include "RHIGlobals.h"

// Regions closer than this share a lock: each lock costs a map and a copy of its whole range, so a small gap costs less
// to transfer than to lock around.
static constexpr int64 TmvUploadStagingMaxGapPerLock = 64 * 1024;

/**
 * Copies InPackedBytes, the bytes of InSortedRegions back to back, to the regions' offsets of InUploadBuffer. With
 * InDstBuffer, also copies each run of regions from InUploadBuffer to the same offsets of InDstBuffer before the next
 * lock. Returns the number of those copies.
 */
static int32 TmvCopyRegionsToUploadBuffer(FRHICommandListImmediate& InRHICmdList, FRHIBuffer* InUploadBuffer, FRHIBuffer* InDstBuffer, TConstArrayView<FTmvMediaBufferRegion> InSortedRegions, const uint8* InPackedBytes)
{
	if (InSortedRegions.IsEmpty())
	{
		return 0;
	}

	// The first lock discards the buffer's previous contents, and the next ones write to the same memory without
	// discarding it. Without that mode every lock discards, which is safe once the copies of the runs before it are
	// recorded, but leaves only the last run in the buffer when there's no InDstBuffer: then a single lock covers all.
	const bool bNoOverwrite = GRHISupportsMapWriteNoOverwrite;
	const int64 MaxGap = (bNoOverwrite || InDstBuffer) ? TmvUploadStagingMaxGapPerLock : MAX_int64;
	bool bFirstLock = true;
	int32 RunFirst = 0;
	int64 RunEnd = InSortedRegions[0].Offset + InSortedRegions[0].Size;
	const uint8* Source = InPackedBytes;
	int32 NumCopies = 0;

	// Bytes of a run between its regions are left undefined: only the regions are copied out of the upload buffer.
	auto LockAndCopyRun = [&](int32 InRunEndIndex)
	{
		const int64 RunBegin = InSortedRegions[RunFirst].Offset;
		uint8* Mapped = static_cast<uint8*>(InRHICmdList.LockBuffer(InUploadBuffer, static_cast<uint32>(RunBegin), static_cast<uint32>(RunEnd - RunBegin),
			(bFirstLock || !bNoOverwrite) ? RLM_WriteOnly : RLM_WriteOnly_NoOverwrite));
		for (int32 Index = RunFirst; Index < InRunEndIndex; ++Index)
		{
			FMemory::Memcpy(Mapped + (InSortedRegions[Index].Offset - RunBegin), Source, InSortedRegions[Index].Size);
			Source += InSortedRegions[Index].Size;
		}
		InRHICmdList.UnlockBuffer(InUploadBuffer);
		bFirstLock = false;

		if (InDstBuffer)
		{
			for (int32 Index = RunFirst; Index < InRunEndIndex; ++Index)
			{
				const FTmvMediaBufferRegion& Region = InSortedRegions[Index];
				InRHICmdList.CopyBufferRegion(InDstBuffer, Region.Offset, InUploadBuffer, Region.Offset, Region.Size);
				++NumCopies;
			}
		}
	};

	for (int32 Index = 1; Index < InSortedRegions.Num(); ++Index)
	{
		const int64 RegionEnd = InSortedRegions[Index].Offset + InSortedRegions[Index].Size;
		if (InSortedRegions[Index].Offset - RunEnd > MaxGap)
		{
			LockAndCopyRun(Index);
			RunFirst = Index;
			RunEnd = RegionEnd;
		}
		else
		{
			RunEnd = FMath::Max(RunEnd, RegionEnd);
		}
	}
	LockAndCopyRun(InSortedRegions.Num());
	return NumCopies;
}

int32 FTmvMediaUploadSnapshot::CopyToBuffer(FRHICommandListImmediate& InRHICmdList, FRHIBuffer* InUploadBuffer, FRHIBuffer* InDstBuffer) const
{
	if (!InUploadBuffer || !InDstBuffer)
	{
		return 0;
	}
	return TmvCopyRegionsToUploadBuffer(InRHICmdList, InUploadBuffer, InDstBuffer, Regions, Bytes.GetData());
}

FTmvMediaUploadStaging::FTmvMediaUploadStaging(SIZE_T InSize)
	: Data(static_cast<uint8*>(FMemory::Malloc(InSize, 16)))
	, Size(InSize)
{
}

FTmvMediaUploadStaging::~FTmvMediaUploadStaging()
{
	FMemory::Free(Data);
}

bool FTmvMediaUploadStaging::CanKeepBuffersMapped()
{
	// D3D11 uses the RHI's buffered lock, which uploads a locked buffer's bytes only at its unlock.
	return RHIGetInterfaceType() != ERHIInterfaceType::D3D11;
}

FTmvMediaUploadSnapshot FTmvMediaUploadStaging::Snapshot(TConstArrayView<FTmvMediaBufferRegion> InRegions, int64 InUploadSize) const
{
	FTmvMediaUploadSnapshot Result;
	if (!Data)
	{
		return Result;
	}

	const int64 UploadSize = FMath::Min(static_cast<int64>(Size), InUploadSize);
	if (InRegions.IsEmpty())
	{
		if (UploadSize > 0)
		{
			Result.Regions.Add({0, UploadSize});
		}
	}
	else
	{
		TArray<FTmvMediaBufferRegion> Clamped;
		Clamped.Reserve(InRegions.Num());
		for (const FTmvMediaBufferRegion& Region : InRegions)
		{
			const int64 RegionBegin = FMath::Max<int64>(Region.Offset, 0);
			const int64 RegionEnd = FMath::Min(Region.Offset + Region.Size, UploadSize);
			if (RegionEnd > RegionBegin)
			{
				Clamped.Add({RegionBegin, RegionEnd - RegionBegin});
			}
		}
		Clamped.Sort([](const FTmvMediaBufferRegion& A, const FTmvMediaBufferRegion& B) { return A.Offset < B.Offset; });

		// Regions can overlap, e.g. the full rows of side-by-side scanline tiles: merge them so their bytes are copied once.
		Result.Regions.Reserve(Clamped.Num());
		for (const FTmvMediaBufferRegion& Region : Clamped)
		{
			FTmvMediaBufferRegion* Last = Result.Regions.IsEmpty() ? nullptr : &Result.Regions.Last();
			if (Last && Region.Offset <= Last->Offset + Last->Size)
			{
				Last->Size = FMath::Max(Last->Size, Region.Offset + Region.Size - Last->Offset);
			}
			else
			{
				Result.Regions.Add(Region);
			}
		}
	}

	int64 NumBytes = 0;
	for (const FTmvMediaBufferRegion& Region : Result.Regions)
	{
		NumBytes += Region.Size;
	}
	Result.Bytes.SetNumUninitialized(NumBytes);
	uint8* Destination = Result.Bytes.GetData();
	for (const FTmvMediaBufferRegion& Region : Result.Regions)
	{
		FMemory::Memcpy(Destination, Data + Region.Offset, Region.Size);
		Destination += Region.Size;
	}
	return Result;
}

void FTmvMediaUploadStaging::CopyAllToUploadBuffer(FRHICommandListImmediate& InRHICmdList, FRHIBuffer* InUploadBuffer) const
{
	if (!InUploadBuffer || !Data)
	{
		return;
	}

	const int64 UploadSize = FMath::Min(static_cast<int64>(Size), static_cast<int64>(InUploadBuffer->GetSize()));
	if (UploadSize > 0)
	{
		const FTmvMediaBufferRegion All = {0, UploadSize};
		TmvCopyRegionsToUploadBuffer(InRHICmdList, InUploadBuffer, nullptr, MakeArrayView(&All, 1), Data);
	}
}
