// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "RHIFwd.h"

class FRHICommandListImmediate;

/** A byte range of an upload buffer. */
struct FTmvMediaBufferRegion
{
	int64 Offset;
	int64 Size;
};

/** The bytes of some regions of an FTmvMediaUploadStaging, copied when their upload is queued. */
class FTmvMediaUploadSnapshot
{
public:
	bool IsEmpty() const { return Regions.IsEmpty(); }

	/**
	 * Copies the bytes to their offsets of InDstBuffer through InUploadBuffer, locking regions far apart separately and
	 * copying each lock's regions before the next lock. InDstBuffer must be in CopyDest. Render thread. Returns the
	 * number of buffer copies.
	 */
	int32 CopyToBuffer(FRHICommandListImmediate& InRHICmdList, FRHIBuffer* InUploadBuffer, FRHIBuffer* InDstBuffer) const;

private:
	friend class FTmvMediaUploadStaging;

	/** Sorted by offset. */
	TArray<FTmvMediaBufferRegion> Regions;

	/** The regions' bytes, back to back. */
	TArray64<uint8> Bytes;
};

/**
 * CPU memory that decoders write an upload buffer's bytes to, on RHIs that can't keep a buffer mapped. D3D11 holds the
 * writes to a locked buffer until its unlock, so a buffer locked for its whole life never receives them. There, the
 * upload buffer is filled from this memory right before the copies out of it.
 */
class FTmvMediaUploadStaging
{
public:
	explicit FTmvMediaUploadStaging(SIZE_T InSize);
	~FTmvMediaUploadStaging();

	FTmvMediaUploadStaging(const FTmvMediaUploadStaging&) = delete;
	FTmvMediaUploadStaging& operator=(const FTmvMediaUploadStaging&) = delete;

	/** Whether the RHI keeps a locked buffer mapped, so decoders can write to the upload buffer itself. */
	static bool CanKeepBuffersMapped();

	void* GetData() const { return Data; }

	/**
	 * Copies regions of this memory, clamped to the first InUploadSize bytes; no regions copies all of it. Call it while
	 * no decoder writes to those regions: the render thread reads the copy, so decoders can write again once it returns.
	 */
	FTmvMediaUploadSnapshot Snapshot(TConstArrayView<FTmvMediaBufferRegion> InRegions, int64 InUploadSize) const;

	/** Copies all of this memory to InUploadBuffer. Render thread, while no decoder writes to this memory. */
	void CopyAllToUploadBuffer(FRHICommandListImmediate& InRHICmdList, FRHIBuffer* InUploadBuffer) const;

private:
	uint8* Data = nullptr;
	SIZE_T Size = 0;
};
