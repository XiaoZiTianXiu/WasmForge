// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CQTest.h"

#include "DynamicRHI.h"
#include "Misc/ScopedCVar.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "RHIGPUReadback.h"
#include "RHIResources.h"
#include "SampleConverter/TmvMediaFrameMipBufferPool.h"
#include "SampleConverter/TmvMediaFrameMipStructuredBuffer.h"
#include "SampleConverter/TmvMediaTileResidency.h"
#include "UnifiedBuffer.h"

namespace UE::TmvMedia::Tests
{
	/** A tiled RGBA16 mip with 64x64 tiles. */
	static FTmvMediaFrameMipInfo MakeTiledMipInfo(FIntPoint InNumTiles)
	{
		constexpr int32 TileSize = 64;
		constexpr int32 NumComponents = 4;

		FTmvMediaFrameMipInfo MipInfo;
		MipInfo.Width = InNumTiles.X * TileSize;
		MipInfo.Height = InNumTiles.Y * TileSize;
		MipInfo.NumComponents = NumComponents;
		MipInfo.TileWidth = TileSize;
		MipInfo.TileHeight = TileSize;
		MipInfo.NumTiles = InNumTiles;
		MipInfo.Layout = ETmvMediaFrameBufferLayout::Tiled;

		FTmvMediaFramePlaneInfo& Plane = MipInfo.Planes.AddDefaulted_GetRef();
		Plane.NumComponents = NumComponents;
		Plane.BitDepth = 16;
		Plane.Width = TileSize;
		Plane.Height = TileSize;
		Plane.Stride = TileSize * NumComponents * sizeof(uint16);
		Plane.NumLines = TileSize;
		return MipInfo;
	}

	/**
	 * Reads the first bytes of the structured buffer behind a shader resource view back from the GPU. TMV doesn't
	 * create its buffers as copy sources, so a compute pass copies them into one first.
	 */
	static TArray<uint8> ReadBack(const FShaderResourceViewRHIRef& InView, uint32 InNumBytes)
	{
		TArray<uint8> Bytes;
		ENQUEUE_RENDER_COMMAND(TmvMipBufferTestReadBack)([InView, InNumBytes, &Bytes](FRHICommandListImmediate& RHICmdList)
		{
			FRHIBuffer* Buffer = InView->GetBuffer();
			const uint32 Stride = Buffer->GetStride();
			const uint32 NumElements = InNumBytes / Stride;

			FRDGBufferDesc SourceDesc = FRDGBufferDesc::CreateStructuredDesc(Stride, Buffer->GetSize() / Stride);
			SourceDesc.Usage = Buffer->GetUsage();
			TRefCountPtr<FRDGPooledBuffer> PooledSource = new FRDGPooledBuffer(RHICmdList, Buffer, SourceDesc, SourceDesc.NumElements, TEXT("TmvMipBufferTestSource"));

			FRDGBufferDesc CopyDesc = FRDGBufferDesc::CreateStructuredDesc(Stride, NumElements);
			CopyDesc.Usage |= EBufferUsageFlags::SourceCopy;

			FRHIGPUBufferReadback Readback("TmvMipBufferTestReadBack");
			FRDGBuilder GraphBuilder(RHICmdList);
			FRDGBufferRef Source = GraphBuilder.RegisterExternalBuffer(PooledSource);
			FRDGBufferRef Copy = GraphBuilder.CreateBuffer(CopyDesc, TEXT("TmvMipBufferTestCopy"));
			FMemcpyResourceParams CopyParams;
			CopyParams.Count = NumElements;
			CopyParams.SrcOffset = 0;
			CopyParams.DstOffset = 0;
			MemcpyResource(GraphBuilder, GraphBuilder.CreateUAV(Copy), GraphBuilder.CreateSRV(Source), CopyParams);
			AddEnqueueCopyPass(GraphBuilder, &Readback, Copy, InNumBytes);
			GraphBuilder.Execute();

			// The copy has run once the GPU is idle. Not gated on IsReady(): some RHIs only signal the readback's fence
			// at the end of a frame.
			RHICmdList.SubmitAndBlockUntilGPUIdle();
			if (const uint8* Data = static_cast<const uint8*>(Readback.Lock(InNumBytes)))
			{
				Bytes.Append(Data, static_cast<int32>(InNumBytes));
				Readback.Unlock();
			}
		});
		FlushRenderingCommands();
		return Bytes;
	}
}

TEST_CLASS(FTmvMediaFrameMipBufferPoolTests, "System.Plugins.TmvMedia.MipBufferPool")
{
	/**
	 * The pool reuses buffers by byte size, so a local buffer left by a mip that isn't virtualized can match a
	 * virtualized mip. While the shared tile pool is on, the virtualized mip must still get a buffer in it.
	 */
	TEST_METHOD(VirtualizedMipGetsSharedTilePoolBuffer)
	{
		using namespace UE::TmvMedia::Tests;
		FScopedCVar<int32> Virtualize(TEXT("r.TmvMedia.VirtualizeMipBuffers"), 1);
		FScopedCVar<int32> SharedTilePool(TEXT("r.TmvMedia.UseSharedTilePool"), 1);
		FScopedCVar<int32> BudgetBase(TEXT("r.TmvMedia.MipBudgetBase"), 2);
		FScopedCVar<int32> BudgetMin(TEXT("r.TmvMedia.MipBudgetMin"), 1);
		FScopedCVar<int32> MaxPooledBuffers(TEXT("r.TmvMedia.MaxPooledBuffersPerSize"), 1);

		// Both get two tile slots: all of the small mip's tiles, and the large mip's budget.
		const FTmvMediaFrameMipInfo SmallMip = MakeTiledMipInfo(FIntPoint(2, 1));
		const FTmvMediaFrameMipInfo LargeMip = MakeTiledMipInfo(FIntPoint(4, 4));
		ASSERT_THAT(IsFalse(SmallMip.IsVirtualized()));
		ASSERT_THAT(IsTrue(LargeMip.IsVirtualized()));
		ASSERT_THAT(AreEqual(SmallMip.GetBudgetedMemorySizeInBytes(), LargeMip.GetBudgetedMemorySizeInBytes()));

		TSharedRef<FTmvMediaFrameMipBufferPool, ESPMode::ThreadSafe> Pool = MakeShared<FTmvMediaFrameMipBufferPool, ESPMode::ThreadSafe>();
		{
			FTmvMediaFrameMipBufferHandle LocalBuffer = Pool->AcquireBuffer(SmallMip);
			ASSERT_THAT(IsTrue(LocalBuffer.IsValid()));
			if (!LocalBuffer)
			{
				return;
			}
			LocalBuffer->WaitAllocation();
		}

		FTmvMediaFrameMipBufferHandle Buffer = Pool->AcquireBuffer(LargeMip);
		ASSERT_THAT(IsTrue(Buffer.IsValid()));
		if (!Buffer)
		{
			return;
		}
		ASSERT_THAT(IsTrue(Buffer->IsStructuredBuffer()));
		ASSERT_THAT(IsTrue(static_cast<const FTmvMediaFrameMipStructuredBuffer*>(Buffer.Get())->IsSharedMode()));

		Buffer.Reset();
		FlushRenderingCommands();
	}

	/** A mip that doesn't allow virtualization gets a local buffer for all its tiles, even with the shared tile pool on. */
	TEST_METHOD(MipWithoutVirtualizationGetsFullLocalBuffer)
	{
		using namespace UE::TmvMedia::Tests;
		FScopedCVar<int32> Virtualize(TEXT("r.TmvMedia.VirtualizeMipBuffers"), 1);
		FScopedCVar<int32> SharedTilePool(TEXT("r.TmvMedia.UseSharedTilePool"), 1);
		FScopedCVar<int32> BudgetBase(TEXT("r.TmvMedia.MipBudgetBase"), 2);
		FScopedCVar<int32> BudgetMin(TEXT("r.TmvMedia.MipBudgetMin"), 1);

		FTmvMediaFrameMipInfo Mip = MakeTiledMipInfo(FIntPoint(4, 4));
		ASSERT_THAT(IsTrue(Mip.IsVirtualized()));
		Mip.bAllowVirtualization = false;
		ASSERT_THAT(IsFalse(Mip.IsVirtualized()));

		TSharedRef<FTmvMediaFrameMipBufferPool, ESPMode::ThreadSafe> Pool = MakeShared<FTmvMediaFrameMipBufferPool, ESPMode::ThreadSafe>();
		FTmvMediaFrameMipBufferHandle Buffer = Pool->AcquireBuffer(Mip);
		ASSERT_THAT(IsTrue(Buffer.IsValid()));
		if (!Buffer)
		{
			return;
		}
		Buffer->WaitAllocation();

		ASSERT_THAT(IsTrue(Buffer->IsStructuredBuffer()));
		ASSERT_THAT(IsFalse(static_cast<const FTmvMediaFrameMipStructuredBuffer*>(Buffer.Get())->IsSharedMode()));
		ASSERT_THAT(IsFalse(Buffer->IsAllocatedVirtualized()));
		ASSERT_THAT(AreEqual(Mip.GetMemorySizeInBytes(), Buffer->GetAllocatedBufferSize()));

		Buffer.Reset();
		FlushRenderingCommands();
	}
};

// Reads the grown buffer back from the GPU, which the null RHI can't do.
TEST_CLASS_WITH_FLAGS(FTmvMediaFrameMipBufferGrowTests, "System.Plugins.TmvMedia.MipBufferPool", DefaultFlags | EAutomationTestFlags::NonNullRHI)
{
	/**
	 * Growing a virtualized buffer outside the shared tile pool must keep the tiles already decoded in it. The grow
	 * copies them into the new buffer on the GPU; D3D12 asserts if the source and destination are suballocated from
	 * the same resource.
	 */
	TEST_METHOD(LocalBufferGrowKeepsDecodedTiles)
	{
		using namespace UE::TmvMedia::Tests;

		// D3D11 only hands a dynamic buffer's CPU writes to the GPU when it is unmapped, and TMV keeps its upload
		// buffers mapped, so no decoded tile ever reaches the GPU there.
		if (RHIGetInterfaceType() == ERHIInterfaceType::D3D11)
		{
			TestRunner->AddInfo(TEXT("Skipped: TMV's upload buffers don't reach the GPU on D3D11"));
			return;
		}

		FScopedCVar<int32> Virtualize(TEXT("r.TmvMedia.VirtualizeMipBuffers"), 1);
		FScopedCVar<int32> SharedTilePool(TEXT("r.TmvMedia.UseSharedTilePool"), 0);
		FScopedCVar<int32> BudgetBase(TEXT("r.TmvMedia.MipBudgetBase"), 2);
		FScopedCVar<int32> BudgetMin(TEXT("r.TmvMedia.MipBudgetMin"), 1);
		FScopedCVar<int32> GrowOnDemand(TEXT("r.TmvMedia.GrowMipBuffersOnDemand"), 1);
		FScopedCVar<int32> BudgetMax(TEXT("r.TmvMedia.MipBudgetMax"), 0);

		const FTmvMediaFrameMipInfo Mip = MakeTiledMipInfo(FIntPoint(4, 4));
		ASSERT_THAT(IsTrue(Mip.IsVirtualized()));

		TSharedRef<FTmvMediaFrameMipBufferPool, ESPMode::ThreadSafe> Pool = MakeShared<FTmvMediaFrameMipBufferPool, ESPMode::ThreadSafe>();
		FTmvMediaFrameMipBufferHandle Buffer = Pool->AcquireBuffer(Mip);
		ASSERT_THAT(IsTrue(Buffer.IsValid()));
		if (!Buffer)
		{
			return;
		}
		Buffer->WaitAllocation();

		const FTmvMediaTileResidency* Residency = Buffer->GetResidency();
		uint8* Mapped = static_cast<uint8*>(Buffer->GetMappedBuffer());
		ASSERT_THAT(IsNotNull(Residency));
		ASSERT_THAT(IsNotNull(Mapped));
		if (!Residency || !Mapped)
		{
			return;
		}
		ASSERT_THAT(AreEqual(2, Residency->Capacity));

		const SIZE_T DecodedSize = Buffer->GetAllocatedBufferSize();
		TArray<uint8> DecodedTiles;
		DecodedTiles.SetNumUninitialized(static_cast<int32>(DecodedSize));
		for (int32 Index = 0; Index < DecodedTiles.Num(); ++Index)
		{
			DecodedTiles[Index] = static_cast<uint8>(Index * 7 + 3);
		}
		FMemory::Memcpy(Mapped, DecodedTiles.GetData(), DecodedSize);
		// No tile regions: uploads the whole buffer, as after a full decode.
		Buffer->CopyTileRegions(0, Mip, {}, {});

		// Several grows, so the old and new buffers get a chance to share a resource.
		while (Residency->Capacity < Mip.GetWorstCaseTileCount())
		{
			const int32 PreviousCapacity = Residency->Capacity;
			ASSERT_THAT(IsTrue(Buffer->EnsureCapacityFor(PreviousCapacity + 1)));
			ASSERT_THAT(AreEqual(PreviousCapacity * 2, Residency->Capacity));
		}
		ASSERT_THAT(AreEqual(Mip.GetMemorySizeInBytes(), Buffer->GetAllocatedBufferSize()));

		const TArray<uint8> GrownTiles = ReadBack(Buffer->GetShaderResourceView(0), static_cast<uint32>(DecodedSize));
		ASSERT_THAT(AreEqual(DecodedTiles.Num(), GrownTiles.Num()));
		ASSERT_THAT(IsTrue(FMemory::Memcmp(GrownTiles.GetData(), DecodedTiles.GetData(), DecodedSize) == 0));

		Buffer.Reset();
		FlushRenderingCommands();
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
