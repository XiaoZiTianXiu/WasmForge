// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ApvMediaTmvDecoder.h"

#include "Apv/ApvDecoder.h"
#include "Apv/ApvMipBufferUtils.h"
#include "Apv/ApvParser.h"
#include "ApvMediaLog.h"
#include "DynamicRHI.h"
#include "HAL/IConsoleManager.h"
#include "Math/IntRect.h"
#include "Misc/ScopeExit.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "SampleConverter/TmvMediaFrameMipBuffer.h"
#include "SampleConverter/TmvMediaTileResidency.h"
#include "SampleConverter/TmvSharedTilePool.h"

// When enabled, the APV decoder produces tile-major mip buffers (each tile
// stored contiguously with planes interleaved within the tile) instead of
// the historical scanline-strided layout. Tiled buffers let the
// structured-buffer upload path issue one CopyBufferRegion per dirty tile
// (~256 KB each, no overcopy in X) rather than per-row regions that copy
// the full plane width. This is the layout the renderer's TiledPartial
// path expects, and is the default (1) - the tiled upload path is active
// end-to-end. Set 0 to fall back to the historical scanline pipeline. The
// CVar is latched at mip-info creation time so toggling mid-clip does not tear.
int32 GTmvUseTiledLayoutForApv = 1;
static FAutoConsoleVariableRef CVarTmvUseTiledLayoutForApv(
	TEXT("r.TmvMedia.UseTiledLayoutForApv"),
	GTmvUseTiledLayoutForApv,
	TEXT("If 1 (default), the APV decoder emits tile-major mip buffers (each tile is ")
	TEXT("one contiguous block of all planes); if 0, the scanline layout. ")
	TEXT("Tiled enables per-tile CopyBufferRegion uploads via the structured-buffer ")
	TEXT("path (eliminates X overcopy and per-row call-count explosion). The tile ")
	TEXT("destinations are addressed by the caller, so no decoder-side layout support ")
	TEXT("is needed. Latched at mip-info creation time."),
	ECVF_Default | ECVF_RenderThreadSafe);

// A decode that spans several mips issues one library call per mip, and each fills
// the decoder's thread pool and drains it again, so the ragged tail of every mip is
// paid separately - and a mip with fewer tiles than there are threads cannot fill
// them at all. Batching hands all the mips over at once so the tail is paid once.
// Read per decode, so an A/B needs only a different setting between runs.
static TAutoConsoleVariable<int32> CVarTmvApvBatchMipDecode(
	TEXT("r.TmvMedia.ApvBatchMipDecode"),
	1,
	TEXT("If 1 (default), all the mips of one decode are decoded by a single oapvd_decode_tiles_multi() ")
	TEXT("call, so their tiles share one fill of the decoder's thread pool; if 0, ")
	TEXT("one oapvd_decode_tiles() call per mip. Output is identical either way. Read per ")
	TEXT("decode, so it can be changed without restarting."),
	ECVF_Default | ECVF_RenderThreadSafe);

namespace UE::ApvMedia
{
	/**
	 * One tile to decode: where it sits in the frame, and which destination slot it
	 * belongs in.
	 *
	 * Slot is the tile's index in the mip buffer's slot pool, which is the raster index
	 * itself unless the virtualized path is routing tiles into a bounded pool.
	 */
	struct FApvTilePlacement
	{
		FIntPoint Coord = FIntPoint::ZeroValue;
		int32 Slot = 0;
	};

	/**
	 * Fills OutPlacements with the tiles covering InTileRegions, each placed at its own
	 * raster index.
	 *
	 * This is the non-virtualized path, where the mip buffer holds every tile of the
	 * frame and a tile's slot is just where it falls in raster order.
	 */
	void SetupTilePlacements(
		const TArray<FIntRect>& InTileRegions,
		const FIntPoint& InNumTiles,
		TArray<FApvTilePlacement>& OutPlacements)
	{
		OutPlacements.Reset();
		for (const FIntRect& TileRegion : InTileRegions)
		{
			// This clamp is to make sure that tile region is not out of bounds in case the region wasn't calculated incorrectly for some reason.
			const FIntRect& ClampedTileRegion = FIntRect(
				FIntPoint(FMath::Max(TileRegion.Min.X, 0), FMath::Max(TileRegion.Min.Y, 0)),
				FIntPoint(FMath::Min(TileRegion.Max.X, InNumTiles.X), FMath::Min(TileRegion.Max.Y, InNumTiles.Y)));

			for (int32 TileRow = ClampedTileRegion.Min.Y; TileRow < ClampedTileRegion.Max.Y; TileRow++)
			{
				for (int32 TileCol = ClampedTileRegion.Min.X; TileCol < ClampedTileRegion.Max.X; TileCol++)
				{
					FApvTilePlacement& Placement = OutPlacements.Emplace_GetRef();
					Placement.Coord = FIntPoint(TileCol, TileRow);
					Placement.Slot = TileRow * InNumTiles.X + TileCol;
				}
			}
		}
	}

	/** A frame PBU located inside an access unit. */
	struct FApvFramePbu
	{
		/** Byte offset of the PBU within the access unit, i.e. past its 4-byte length field. */
		int64 Offset = 0;

		/** Size of the PBU in bytes, as stated by that length field. */
		int32 Size = 0;
	};

	/**
	 * Records every frame PBU in the access unit, in bitstream order, so that mip N is
	 * OutFramePbus[N].
	 *
	 * oapvd_decode_tiles() decodes one frame, and takes that frame's PBU rather than the
	 * enclosing access unit, so locating the mips is the caller's job. The walk reads only
	 * the length field ahead of each PBU and the three header bytes behind it, so it stays
	 * off the tile pages that a selective decode exists to avoid touching.
	 */
	bool LocateFramePbus(const uint8* InAccessUnit, int64 InAccessUnitSize, TArray<FApvFramePbu>& OutFramePbus)
	{
		// Access unit layout: a 4-byte length, the 4-byte signature, then a repeating
		// [4-byte pbu length][pbu]. Every length field is big endian.
		auto ReadLength = [](const uint8* InAt) -> int64
		{
			return (static_cast<int64>(InAt[0]) << 24) | (static_cast<int64>(InAt[1]) << 16)
				| (static_cast<int64>(InAt[2]) << 8) | static_cast<int64>(InAt[3]);
		};

		constexpr int64 LengthFieldSize = 4;
		constexpr int64 SignatureSize = 4;
		constexpr int64 FirstPbuOffset = LengthFieldSize + SignatureSize;

		if (InAccessUnitSize < FirstPbuOffset)
		{
			return false;
		}

		const uint32 Signature = static_cast<uint32>(ReadLength(InAccessUnit + LengthFieldSize));
		if (Signature != Apv1Signature)
		{
			return false;
		}

		// The access unit's own length field bounds the walk, but only as far as the buffer
		// actually extends: a truncated file must not carry the walk past the mapping.
		const int64 StatedEnd = LengthFieldSize + ReadLength(InAccessUnit);
		const int64 AccessUnitEnd = FMath::Min(StatedEnd, InAccessUnitSize);

		int64 Offset = FirstPbuOffset;
		while (Offset + LengthFieldSize < AccessUnitEnd)
		{
			const int64 PbuSize = ReadLength(InAccessUnit + Offset);
			const int64 PbuOffset = Offset + LengthFieldSize;

			if (PbuSize <= 0 || PbuOffset + PbuSize > AccessUnitEnd || PbuSize > MAX_int32)
			{
				return false;
			}

			oapv_pbu_info_t PbuInfo;
			FMemory::Memzero(&PbuInfo, sizeof(oapv_pbu_info_t));
			const int Err = oapvd_info_pbu(
				const_cast<uint8*>(InAccessUnit) + PbuOffset,
				static_cast<int>(PbuSize),
				&PbuInfo);

			if (OAPV_FAILED(Err))
			{
				return false;
			}

			// The same frames FApvParser::ParseFrameInfo lists as mips, so the index of a
			// frame here is its mip level there.
			if (PbuInfo.pbu_type == OAPV_PBU_TYPE_PRIMARY_FRAME || PbuInfo.pbu_type == OAPV_PBU_TYPE_NON_PRIMARY_FRAME)
			{
				FApvFramePbu& FramePbu = OutFramePbus.Emplace_GetRef();
				FramePbu.Offset = PbuOffset;
				FramePbu.Size = static_cast<int32>(PbuSize);
			}

			Offset = PbuOffset + PbuSize;
		}

		return !OutFramePbus.IsEmpty();
	}

	/**
	 * Fills OutTileRequests with one request per placement, addressing each tile's
	 * destination directly.
	 *
	 * oapvd_decode_tiles() takes an address and a row stride per component and per tile,
	 * so the tile-major packing that the upload path wants is expressed by pointing each
	 * request at its own slot inside the mip buffer. That is also what makes the bounded
	 * slot pool work: a tile's address comes from its slot, not from where it sits in the
	 * frame.
	 *
	 * Requests come out in ascending tile index, because the decoder reads the tiles in
	 * that order and keeps the read moving forward through the bitstream.
	 */
	bool SetupTileRequests(
		const FTmvMediaFrameMipInfo& InMipInfo,
		FTmvMediaFrameMipBuffer& InMipBuffer,
		TArrayView<const FApvTilePlacement> InPlacements,
		TArray<oapv_tile_req_t>& OutTileRequests)
	{
		const int32 NumPlanes = FMath::Min(InMipInfo.Planes.Num(), static_cast<int32>(OAPV_MAX_CC));
		if (NumPlanes <= 0 || InMipInfo.NumTiles.X <= 0)
		{
			return false;
		}

		// GetPlaneBufferForComponent returns:
		//   - scanline: the start of plane c in the mip buffer
		//   - tiled:    the intra-tile offset of plane c within tile 0, i.e. the buffer
		//               base plus the offset plane c has inside every slot
		// Either is the base that a tile's own address is measured from below.
		uint8* PlaneBases[OAPV_MAX_CC] = {};
		for (int32 PlaneIndex = 0; PlaneIndex < NumPlanes; ++PlaneIndex)
		{
			PlaneBases[PlaneIndex] = static_cast<uint8*>(InMipBuffer.GetPlaneBufferForComponent(PlaneIndex));
			if (!PlaneBases[PlaneIndex])
			{
				UE_LOGF(LogApvMedia, Warning,
					"SetupTileRequests: GetPlaneBufferForComponent(%d) returned null for mip=%d - decode will be skipped (this frame's tile bytes won't reach the buffer; shader will read stale/uninit slot bytes if rendered before next decode lands).",
					PlaneIndex, InMipInfo.MipLevel);
				return false;
			}
		}

		const bool bIsTiled = (InMipInfo.Layout == ETmvMediaFrameBufferLayout::Tiled);
		const int64 SlotSizeBytes = static_cast<int64>(InMipInfo.GetAllPlaneMemorySizeInBytes());
		const int32 ColorSpace = GetApvColorSpace(InMipInfo);

		OutTileRequests.Reset(InPlacements.Num());
		for (const FApvTilePlacement& Placement : InPlacements)
		{
			oapv_tile_req_t& TileRequest = OutTileRequests.Emplace_GetRef();
			FMemory::Memzero(&TileRequest, sizeof(oapv_tile_req_t));
			TileRequest.idx = Placement.Coord.Y * InMipInfo.NumTiles.X + Placement.Coord.X;
			TileRequest.imgb.cs = ColorSpace;

			for (int32 PlaneIndex = 0; PlaneIndex < NumPlanes; ++PlaneIndex)
			{
				const FTmvMediaFramePlaneInfo& PlaneInfo = InMipInfo.Planes[PlaneIndex];
				const int64 PlaneSizeBytes = static_cast<int64>(PlaneInfo.GetMemorySizeInBytes());
				int64 TileOffset = 0;

				if (bIsTiled)
				{
					// Tile-major: the slot picks the block, and the plane base already
					// carries the plane's offset inside it. Planes[] describes one tile,
					// so Stride is the intra-tile row advance and the whole plane's worth
					// of bytes is what stands behind this address.
					TileOffset = static_cast<int64>(Placement.Slot) * SlotSizeBytes;
				}
				else
				{
					// Scanline: the tile's address is where it falls inside the full
					// plane. Planes[] describes the picture here, so Stride is the picture
					// row advance and the capacity left is what remains of the plane.
					const int32 WidthRatio = FMath::Max<int32>(1, PlaneInfo.WidthRatio);
					const int32 HeightRatio = FMath::Max<int32>(1, PlaneInfo.HeightRatio);
					const int32 BytesPerSample = (PlaneInfo.BitDepth + 7) / 8;
					const int64 TileX = static_cast<int64>(Placement.Coord.X) * (InMipInfo.TileWidth / WidthRatio);
					const int64 TileY = static_cast<int64>(Placement.Coord.Y) * (InMipInfo.TileHeight / HeightRatio);
					TileOffset = TileY * PlaneInfo.Stride + TileX * BytesPerSample;
				}

				TileRequest.imgb.a[PlaneIndex] = PlaneBases[PlaneIndex] + TileOffset;
				TileRequest.imgb.s[PlaneIndex] = static_cast<int>(PlaneInfo.Stride);

				// The capacity behind the address, which the decoder checks the tile
				// against. Tiled destinations always have a whole slot behind them;
				// scanline ones have whatever is left of the plane.
				const int64 Capacity = bIsTiled ? PlaneSizeBytes : (PlaneSizeBytes - TileOffset);
				TileRequest.imgb.bsize[PlaneIndex] = static_cast<int>(FMath::Clamp<int64>(Capacity, 0, MAX_int32));
			}
		}

		// The decoder walks the tiles in ascending index so the bitstream is read front to
		// back; handing them over in that order spares it the reordering.
		OutTileRequests.Sort([](const oapv_tile_req_t& A, const oapv_tile_req_t& B)
		{
			return A.idx < B.idx;
		});

		return !OutTileRequests.IsEmpty();
	}
}

ETmvMediaDecoderResult FApvMediaParser::ParseMipInfos(ITmvMediaDecoderAccessUnit& InAccessUnit, TArray<FTmvMediaFrameMipInfo>& OutMipInfos)
{
	using namespace UE::ApvMedia;
	FApvBitReader BitStreamReader(InAccessUnit.GetFilename(), InAccessUnit.GetUnderlyingArchive());
	if (!BitStreamReader.IsValid())
	{
		return ETmvMediaDecoderResult::Fail;
	}

	// Parse the access unit header
	FApvAccessUnitHeader AccessUnitHeader;
	AccessUnitHeader.Read(BitStreamReader);

	TArray<FApvParserFrameHeader> FrameHeaders;
	FrameHeaders.Reserve(OAPV_MAX_NUM_FRAMES);
	if (!FApvParser::ParseFrameInfo(BitStreamReader, AccessUnitHeader, FrameHeaders) || FrameHeaders.IsEmpty())
	{
		return ETmvMediaDecoderResult::Fail;
	}

	OutMipInfos.Reserve(FrameHeaders.Num());
	for (const FApvParserFrameHeader& FrameHeader : FrameHeaders)
	{
		const FApvFrameInfo& FrameInfo = FrameHeader.FrameHeader.FrameInfo;
		FTmvMediaFrameMipInfo MipInfo;
		MipInfo.MipLevel = OutMipInfos.Num();
		MipInfo.Height = FrameInfo.Height;
		MipInfo.Width = FrameInfo.Width;
		MipInfo.NumComponents = FrameInfo.GetNumComponents();
		MipInfo.ColorModel = ETmvMediaFrameColorModel::YUV;
		MipInfo.ColorInfo.Encoding = GetColorEncoding(static_cast<EApvMediaColorTransfer>(FrameHeader.FrameHeader.ColorDescription.TransferCharacteristic));
		// APV header's transfer characteristic follows ITU-T H.273, we default to BT.2408 reference white.
		const bool bIsHDR = MipInfo.ColorInfo.Encoding == UE::Color::EEncoding::ST2084 || MipInfo.ColorInfo.Encoding == UE::Color::EEncoding::HLG;
		MipInfo.ColorInfo.ReferenceWhiteOverride = bIsHDR ? UE::Color::EReferenceWhite::BT2408 : UE::Color::EReferenceWhite::None;
		MipInfo.ColorInfo.ColorSpace = GetColorSpace(static_cast<EApvMediaColorSpace>(FrameHeader.FrameHeader.ColorDescription.ColorPrimaries));
		MipInfo.ColorInfo.YuvMatrix = GetColorMatrix(static_cast<EApvMediaColorMatrix>(FrameHeader.FrameHeader.ColorDescription.MatrixCoefficients));
		MipInfo.ColorInfo.YuvMatrixRange = GetColorMatrixRange(static_cast<EApvMediaColorMatrixRange>(FrameHeader.FrameHeader.ColorDescription.FullRangeFlag));
		MipInfo.TileWidth = FrameHeader.FrameHeader.TileInfo.GetTileWidthInSamples();
		MipInfo.TileHeight = FrameHeader.FrameHeader.TileInfo.GetTileHeightInSamples();
		MipInfo.NumTiles = FrameHeader.FrameHeader.GetNumTiles();
		// Layout is latched at mip-info creation time. Toggling the CVar mid-clip
		// does not tear because the player rebuilds mip-info on open.
		// Not on Metal: the tiled layout's upload buffers stay locked while decoders write to them, and Metal returns a
		// write lock taken on the render thread as separate memory that only reaches the buffer at its unlock, so the
		// frames would read as zeros.
		const bool bUseTiled = (GTmvUseTiledLayoutForApv != 0) && RHIGetInterfaceType() != ERHIInterfaceType::Metal;
		MipInfo.Layout = bUseTiled
			? ETmvMediaFrameBufferLayout::Tiled
			: ETmvMediaFrameBufferLayout::ScanLine;
		MipInfo.Planes.Reserve(FrameInfo.GetNumComponents());
		const int32 NumBytesPerComp = (FrameInfo.BitDepth + 7)/8;	// This is ceil, so 10, 12 bits take a full 16 bits.
		for (int32 ComponentIndex = 0; ComponentIndex < FrameInfo.GetNumComponents(); ++ComponentIndex)
		{
			FTmvMediaFramePlaneInfo PlaneInfo;
			PlaneInfo.NumComponents = 1;
			PlaneInfo.BitDepth = FrameInfo.BitDepth;
			if (bUseTiled)
			{
				// In tiled mode, Planes[] describes per-tile geometry, not the picture.
				// Stride is the per-row byte advance within a single tile; NumLines is
				// the tile height in component samples. Width/Height stay equal to the
				// picture-plane extent so downstream sizing logic still has it.
				const int32 WidthRatio  = (FrameInfo.GetPlaneWidth(ComponentIndex, false)  != 0)
					? (FrameInfo.Width  / FrameInfo.GetPlaneWidth(ComponentIndex, false))  : 1;
				const int32 HeightRatio = (FrameInfo.GetPlaneHeight(ComponentIndex, false) != 0)
					? (FrameInfo.Height / FrameInfo.GetPlaneHeight(ComponentIndex, false)) : 1;
				const int32 TileWPlane = MipInfo.TileWidth  / FMath::Max(1, WidthRatio);
				const int32 TileHPlane = MipInfo.TileHeight / FMath::Max(1, HeightRatio);
				PlaneInfo.Width       = FrameInfo.GetPlaneWidth(ComponentIndex, false);
				PlaneInfo.Height      = FrameInfo.GetPlaneHeight(ComponentIndex, false);
				PlaneInfo.Stride      = TileWPlane * NumBytesPerComp;
				PlaneInfo.NumLines    = TileHPlane;
				PlaneInfo.WidthRatio  = WidthRatio;
				PlaneInfo.HeightRatio = HeightRatio;
			}
			else
			{
				PlaneInfo.Width = FrameInfo.GetPlaneWidth(ComponentIndex, /*bInMBAligned*/ false);
				PlaneInfo.Height = FrameInfo.GetPlaneHeight(ComponentIndex,  /*bInMBAligned*/ false);
				// The decoder writes odd-sized chroma planes rounded up ((Width + 1) / 2 for 4:2:2), so the stride and
				// line count round up too. Width and the ratios keep the size the shader maps pixels with.
				const int32 SubWidth = ComponentIndex == 0 ? 1 : FrameInfo.GetSubWidthC();
				const int32 SubHeight = ComponentIndex == 0 ? 1 : FrameInfo.GetSubHeightC();
				PlaneInfo.Stride = FrameInfo.AlignWidthToMB(FMath::DivideAndRoundUp(static_cast<int32>(FrameInfo.Width), SubWidth)) * NumBytesPerComp;
				PlaneInfo.NumLines = FrameInfo.AlignHeightToMB(FMath::DivideAndRoundUp(static_cast<int32>(FrameInfo.Height), SubHeight));
				PlaneInfo.WidthRatio = PlaneInfo.Width != 0 ? FrameInfo.Width / PlaneInfo.Width : 1;
				PlaneInfo.HeightRatio = PlaneInfo.Height != 0 ? FrameInfo.Height / PlaneInfo.Height : 1;
			}
			PlaneInfo.Type = ETmvMediaFrameComponentType::Int;
			MipInfo.Planes.Add(PlaneInfo);
		}
		OutMipInfos.Add(MipInfo);
	}

	return ETmvMediaDecoderResult::Success;
}

FApvMediaTmvDecoder::FApvMediaTmvDecoder(int32 InNumDecodeThreads)
{
	DecoderContext = MakeUnique<UE::ApvMedia::FApvDecoderContext>(InNumDecodeThreads);
}

FApvMediaTmvDecoder::~FApvMediaTmvDecoder() = default;

ETmvMediaDecoderResult FApvMediaTmvDecoder::Decode(ITmvMediaDecoderAccessUnit& InAccessUnit, TArrayView<FTmvMediaDecoderMipRequest> InMipRequests)
{
	using namespace UE::ApvMedia;

	TRACE_CPUPROFILER_EVENT_SCOPE_TEXT(*FString::Printf(TEXT("ApvMedia.Decode %d"), InAccessUnit.GetFrameId()));

	if (!DecoderContext || !DecoderContext->IsValid())
	{
		return ETmvMediaDecoderResult::Fail;
	}

	// Just early out if there is nothing to do.
	if (InMipRequests.IsEmpty())
	{
		return ETmvMediaDecoderResult::Skipped;
	}

	// Acquire read locks on every shared pool referenced by the incoming mip
	// requests. The async grow path takes a write lock for its buffer swap;
	// holding read locks here guarantees the mapped pointers we obtain via
	// GetPlaneBufferForComponent remain valid through every oapvd_decode_tiles
	// call below. Sort by pool pointer for deadlock-free global ordering across
	// concurrent decode threads.
	TArray<const FTmvSharedTilePool*, TInlineAllocator<8>> PoolsToLock;
	for (const FTmvMediaDecoderMipRequest& MipRequest : InMipRequests)
	{
		const FTmvMediaTileResidency* Residency = MipRequest.MipBuffer.IsValid() ? MipRequest.MipBuffer->GetResidency() : nullptr;
		if (Residency && Residency->IsShared())
		{
			const FTmvSharedTilePool* Pool = Residency->SharedPool.Get();
			if (Pool)
			{
				PoolsToLock.AddUnique(Pool);
			}
		}
	}
	PoolsToLock.Sort([](const FTmvSharedTilePool& A, const FTmvSharedTilePool& B)
	{
		return &A < &B;
	});
	const double LockStartT = FPlatformTime::Seconds();
	for (const FTmvSharedTilePool* Pool : PoolsToLock)
	{
		Pool->AcquireReadLock();
	}
	const double LockAcquiredT = FPlatformTime::Seconds();
	const double ReadLockMs = (LockAcquiredT - LockStartT) * 1000.0;
	if (ReadLockMs > 50.0)
	{
		UE_LOGF(LogApvMedia, Display,
			"ApvMediaTmvDecoder.Decode: read-lock acquire took %.0f ms across %d pools (frame %d)",
			ReadLockMs, PoolsToLock.Num(), InAccessUnit.GetFrameId());
	}
	ON_SCOPE_EXIT
	{
		for (int32 i = PoolsToLock.Num() - 1; i >= 0; --i)
		{
			PoolsToLock[i]->ReleaseReadLock();
		}
	};

	// The tiles each mip wants, gathered before the timed section below so that the work
	// shared with the previous multi-mip API stays outside the measurement and only what
	// oapvd_decode_tiles() actually costs the caller lands inside it.
	TArray<TArray<FApvTilePlacement>> MipPlacements;
	MipPlacements.Reserve(InMipRequests.Num());

	for (FTmvMediaDecoderMipRequest& MipRequest : InMipRequests)
	{
		// Snapshot the buffer's pool-side GPU resources while we still hold
		// the pool read lock. The reader's later CopyTileRegions reads from
		// the buffer's own member-captured refs - NOT the pool's live refs at
		// queue time - so a grow that lands between decode and CopyTileRegions
		// can't mis-route the per-tile GPU copy to a fresh empty buffer (the
		// green-frame race). Default no-op for non-shared buffers.
		if (MipRequest.MipBuffer.IsValid())
		{
			MipRequest.MipBuffer->CaptureWriteState();
		}

		TArray<FApvTilePlacement>& Placements = MipPlacements.Emplace_GetRef();

		// Virtualized path: explicit per-tile coords + dst-slot routing. Each tile is
		// written at (slot * tile_size) instead of the natural (row * num_tile_cols + col)
		// offset, so the output buffer can be a bounded slot pool rather than
		// full-tile-count storage. The routing rides on the (Internal) mip buffer, so we
		// read it through the request's MipBuffer handle.
		const TArray<FIntPoint>* TileCoords = nullptr;
		const TArray<int32>* TileDstSlots = nullptr;
		if (MipRequest.MipBuffer.IsValid())
		{
			TileCoords   = &MipRequest.MipBuffer->GetPendingDecodeTileCoords();
			TileDstSlots = &MipRequest.MipBuffer->GetPendingDecodeTileDstSlots();
		}
		if (TileCoords && !TileCoords->IsEmpty() && TileCoords->Num() == TileDstSlots->Num())
		{
			Placements.Reserve(TileCoords->Num());
			for (int32 TileIndex = 0; TileIndex < TileCoords->Num(); ++TileIndex)
			{
				FApvTilePlacement& Placement = Placements.Emplace_GetRef();
				Placement.Coord = (*TileCoords)[TileIndex];
				Placement.Slot = (*TileDstSlots)[TileIndex];
			}
		}
		else
		{
			SetupTilePlacements(MipRequest.TileRegions, MipRequest.MipInfo.NumTiles, Placements);
		}
	}

	// The decoder reads the access unit in place, so it needs the bytes addressable. A
	// memory mapped access unit already is, and costs nothing to hand over: the decoder
	// touches only the pages the selected tiles occupy, and the page faults land on the
	// decoding workers, which is acceptable because decoding is already off the game thread.
	//
	// Anything that cannot be mapped is read into a scratch buffer first. That reads the
	// whole access unit where the mapped path would have read only the selected tiles, so it
	// is the slower route by construction - but it is a fallback for access units that are
	// not mapped, not a path worth tuning.
	const uint8* MappedData = InAccessUnit.GetMappedData();
	const int64 AccessUnitSize = InAccessUnit.GetTotalSize();

	if (AccessUnitSize <= 4)
	{
		UE_LOGF(LogApvMedia, Error, "Access unit %d in file \"%ls\" is too small to decode (%" INT64_FMT " bytes)",
			InAccessUnit.GetFrameId(), *InAccessUnit.GetFilename(), AccessUnitSize);
		return ETmvMediaDecoderResult::Fail;
	}

	// Only used when the access unit is not mapped; declared here so it outlives the
	// decode calls below.
	TArray64<uint8> ScratchAccessUnit;
	const uint8* AccessUnitData = MappedData;

	if (!AccessUnitData)
	{
		if (!InAccessUnit.Seek(0))
		{
			UE_LOGF(LogApvMedia, Error, "Failed to seek access unit %d in file \"%ls\"",
				InAccessUnit.GetFrameId(), *InAccessUnit.GetFilename());
			return ETmvMediaDecoderResult::Fail;
		}

		ScratchAccessUnit.SetNumUninitialized(AccessUnitSize);
		const int64 ReadBytes = InAccessUnit.Read(ScratchAccessUnit.GetData(), AccessUnitSize);
		if (ReadBytes != AccessUnitSize)
		{
			UE_LOGF(LogApvMedia, Error, "Short read on access unit %d in file \"%ls\": %" INT64_FMT " of %" INT64_FMT " bytes",
				InAccessUnit.GetFrameId(), *InAccessUnit.GetFilename(), ReadBytes, AccessUnitSize);
			return ETmvMediaDecoderResult::Fail;
		}
		AccessUnitData = ScratchAccessUnit.GetData();
	}

	// Reported once per path per session at Display, so an A/B can be checked against the log
	// rather than assumed. Seeing both lines in one session means access units disagreed about
	// mappability, which invalidates a comparison between them.
	if (MappedData)
	{
		UE_CALL_ONCE([] { UE_LOGF(LogApvMedia, Display, "TMV decode path: mapped access unit"); });
	}
	else
	{
		UE_CALL_ONCE([] { UE_LOGF(LogApvMedia, Display, "TMV decode path: buffered access unit"); });
	}

	// Cost of the codec calls themselves, accumulated per CSV frame. This is the only thing the
	// two paths differ in, so attributing playback deltas needs it separated from the rest
	// of the decode work (setup, pool locks, tile descriptor build). Decoding runs on
	// workers, so several calls can land in one CSV frame; Accumulate sums them.
	const double DecodeStartSeconds = FPlatformTime::Seconds();

	int32 NumMipsAccepted = 0;
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(ApvMedia.DecodeMultiMips);

		// oapvd_decode_tiles() decodes one frame per call, so the access unit's frame PBUs
		// have to be found before any of them can be asked for. The previous multi-mip
		// entry point did this inside the library.
		TArray<FApvFramePbu> FramePbus;
		FramePbus.Reserve(OAPV_MAX_NUM_FRAMES);
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(ApvMedia.LocateFramePbus);
			if (!LocateFramePbus(AccessUnitData, AccessUnitSize, FramePbus))
			{
				UE_LOGF(LogApvMedia, Error, "Failed to locate the frame PBUs of access unit %d in file \"%ls\"",
					InAccessUnit.GetFrameId(), *InAccessUnit.GetFilename());
				return ETmvMediaDecoderResult::Fail;
			}
		}

		// The mips this decode is going to ask for, gathered before any of them is
		// decoded. The batched call needs all of them in hand at once, and gathering the
		// same way for both paths keeps the only difference between them the library call
		// itself, which is what makes an A/B between the two settings attributable.
		//
		// Every array is sized up front: the frame requests hold pointers into the
		// bitstream and tile-request arrays, so neither may reallocate once those pointers
		// have been taken.
		const int32 MaxBatchedMips = InMipRequests.Num();
		TArray<int32> BatchedMipIndices;
		TArray<oapv_bitb_t> BatchedBitstreams;
		TArray<TArray<oapv_tile_req_t>> BatchedTileRequests;
		BatchedMipIndices.Reserve(MaxBatchedMips);
		BatchedBitstreams.Reserve(MaxBatchedMips);
		BatchedTileRequests.Reserve(MaxBatchedMips);

		for (int32 MipIndex = 0; MipIndex < InMipRequests.Num(); ++MipIndex)
		{
			FTmvMediaDecoderMipRequest& MipRequest = InMipRequests[MipIndex];
			const int32 MipLevel = MipRequest.MipInfo.MipLevel;

			if (!FramePbus.IsValidIndex(MipLevel))
			{
				// The access unit carries fewer frames than the mip requests expect, which
				// means the requests and the bitstream disagree about the clip. Worth
				// saying so: silently skipping the mip would show up only as a stale tile.
				UE_LOGF(LogApvMedia, Error,
					"Access unit %d in file \"%ls\" has %d frame PBUs, but mip %d was requested",
					InAccessUnit.GetFrameId(), *InAccessUnit.GetFilename(), FramePbus.Num(), MipLevel);
				continue;
			}

			if (!MipRequest.MipBuffer.IsValid() || MipPlacements[MipIndex].IsEmpty())
			{
				continue;
			}

			TArray<oapv_tile_req_t> TileRequests;
			if (!SetupTileRequests(MipRequest.MipInfo, *MipRequest.MipBuffer, MipPlacements[MipIndex], TileRequests))
			{
				continue;
			}

			// oapv_bitb_t carries one frame PBU here rather than the whole access unit:
			// addr points at the PBU header, past the 4-byte length field that precedes it.
			const FApvFramePbu& FramePbu = FramePbus[MipLevel];
			oapv_bitb_t& Bitstream = BatchedBitstreams.Emplace_GetRef();
			FMemory::Memzero(&Bitstream, sizeof(oapv_bitb_t));
			// The const_cast is unavoidable: oapv_bitb_t::addr is void*, as it is for every
			// other decode entry point, and a mapping is read-only. The decoder only reads.
			Bitstream.addr = const_cast<uint8*>(AccessUnitData) + FramePbu.Offset;
			Bitstream.ssize = FramePbu.Size;
			Bitstream.bsize = FramePbu.Size;

			BatchedMipIndices.Add(MipIndex);
			BatchedTileRequests.Emplace(MoveTemp(TileRequests));
		}

		const int32 NumBatchedMips = BatchedMipIndices.Num();
		TArray<oapv_frame_req_t> FrameRequests;
		FrameRequests.Reserve(NumBatchedMips);
		for (int32 BatchIndex = 0; BatchIndex < NumBatchedMips; ++BatchIndex)
		{
			oapv_frame_req_t& FrameRequest = FrameRequests.Emplace_GetRef();
			FMemory::Memzero(&FrameRequest, sizeof(oapv_frame_req_t));
			FrameRequest.bitb = &BatchedBitstreams[BatchIndex];
			FrameRequest.num_tiles = BatchedTileRequests[BatchIndex].Num();
			FrameRequest.tile_reqs = BatchedTileRequests[BatchIndex].GetData();
		}

		// Read once per decode, so the two paths can be compared by changing a setting
		// between runs of one build rather than by swapping binaries.
		const bool bBatchMips = CVarTmvApvBatchMipDecode.GetValueOnAnyThread() != 0;

		if (bBatchMips && NumBatchedMips > 0)
		{
			int ret;
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(ApvMedia.DecodeTilesMulti);
				ret = oapvd_decode_tiles_multi(
					DecoderContext->did,
					NumBatchedMips,
					FrameRequests.GetData());
			}

			// One return code covers the whole batch, so a failure is reported against
			// every mip in it: the call does not say which frame stopped it, and claiming
			// success for the others would leave stale tiles being rendered as current.
			const bool bAccepted = OAPV_SUCCEEDED(ret);
			if (!bAccepted)
			{
				UE_LOGF(LogApvMedia, Error, "Failed to decode %d batched mips of frame %d in file \"%ls\": Code %d",
					NumBatchedMips, InAccessUnit.GetFrameId(), *InAccessUnit.GetFilename(), ret);
			}

			for (int32 BatchIndex = 0; BatchIndex < NumBatchedMips; ++BatchIndex)
			{
				FTmvMediaDecoderMipRequest& MipRequest = InMipRequests[BatchedMipIndices[BatchIndex]];
				MipRequest.OutResult = bAccepted ? ETmvMediaDecoderResult::Success : ETmvMediaDecoderResult::Fail;
				MipRequest.OutNumTilesDecoded = bAccepted ? BatchedTileRequests[BatchIndex].Num() : 0;
			}
			NumMipsAccepted += bAccepted ? NumBatchedMips : 0;
		}
		else
		{
			for (int32 BatchIndex = 0; BatchIndex < NumBatchedMips; ++BatchIndex)
			{
				FTmvMediaDecoderMipRequest& MipRequest = InMipRequests[BatchedMipIndices[BatchIndex]];
				const oapv_frame_req_t& FrameRequest = FrameRequests[BatchIndex];

				int ret;
				{
					TRACE_CPUPROFILER_EVENT_SCOPE(ApvMedia.DecodeTiles);
					ret = oapvd_decode_tiles(
						DecoderContext->did,
						FrameRequest.bitb,
						FrameRequest.num_tiles,
						FrameRequest.tile_reqs);
				}

				// One return code covers the whole call: a mip either decoded every tile it
				// asked for or reported the failure that stopped it, so unlike the per-mip
				// status of the multi-mip API there is no partial outcome to fold back in.
				const bool bMipAccepted = OAPV_SUCCEEDED(ret);
				if (!bMipAccepted)
				{
					UE_LOGF(LogApvMedia, Error, "Failed to decode mip %d of frame %d in file \"%ls\": Code %d",
						MipRequest.MipInfo.MipLevel, InAccessUnit.GetFrameId(), *InAccessUnit.GetFilename(), ret);
				}

				MipRequest.OutResult = bMipAccepted ? ETmvMediaDecoderResult::Success : ETmvMediaDecoderResult::Fail;
				MipRequest.OutNumTilesDecoded = bMipAccepted ? FrameRequest.num_tiles : 0;
				NumMipsAccepted += bMipAccepted ? 1 : 0;
			}
		}
	}

	CSV_CUSTOM_STAT_GLOBAL(TmvCodecDecodeMs,
		static_cast<float>((FPlatformTime::Seconds() - DecodeStartSeconds) * 1000.0),
		ECsvCustomStatOp::Accumulate);

	// Nothing was decodable: either every mip request was invalid, or every call failed.
	if (NumMipsAccepted == 0)
	{
		return ETmvMediaDecoderResult::Fail;
	}

	return ETmvMediaDecoderResult::Success;
}
