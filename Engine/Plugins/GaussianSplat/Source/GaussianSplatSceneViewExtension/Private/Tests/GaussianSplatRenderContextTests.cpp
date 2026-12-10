// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GaussianSplatRenderContext.h"
#include "Misc/AutomationTest.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphResources.h"
#include "RenderingThread.h"
#include "RHI.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatRenderContextMemoryTest, "GaussianSplat.RenderContext.BufferMemory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatRenderContextMemoryTest::RunTest(const FString& Parameters)
{
	uint64 EmptyBytes = MAX_uint64;
	uint64 ClusterBytes = 0;
	uint64 ShadingBytes = 0;
	uint64 HardwareBytes = 0;
	uint64 LargeBytes = 0;
	uint64 OverflowBytes = 0;
	ENQUEUE_RENDER_COMMAND(GaussianSplatRenderContextMemory)(
		[&](FRHICommandListImmediate& RHICmdList)
		{
			FRDGBuilder GraphBuilder(RHICmdList);
			GaussianSplat::FRenderBuffers Buffers;
			EmptyBytes = Buffers.GetSizeInBytes();
			Buffers.ClusterIndices = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 3), TEXT("Test.ClusterIndices"));
			Buffers.ClusterCount = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 1), TEXT("Test.ClusterCount"));
			Buffers.ReservedSplatCount = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 1), TEXT("Test.ReservedSplatCount"));
			ClusterBytes = Buffers.GetSizeInBytes();
			Buffers.ShadedSplats = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(24, 7), TEXT("Test.Shaded"));
			Buffers.SplatCount = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 1), TEXT("Test.Count"));
			Buffers.ShadeIndirectArgs = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateIndirectDesc<FRHIDispatchIndirectParameters>(1), TEXT("Test.ShadeArgs"));
			ShadingBytes = Buffers.GetSizeInBytes();
			Buffers.GatheredSplats = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(24, 7), TEXT("Test.Gathered"));
			Buffers.DrawIndirectArgs = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateIndirectDesc<FRHIDrawIndirectParameters>(1), TEXT("Test.DrawArgs"));
			for (int32 Index = 0; Index < 2; ++Index)
			{
				Buffers.SortKeys[Index] = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 7), TEXT("Test.Keys"));
				Buffers.SortValues[Index] = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 7), TEXT("Test.Values"));
			}

			HardwareBytes = Buffers.GetSizeInBytes();
			for (int32 Index = 0; Index < 2; ++Index)
			{
				Buffers.SortKeys[Index] = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 1u << 28), TEXT("Test.LargeKeys"));
				Buffers.SortValues[Index] = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 1u << 28), TEXT("Test.LargeValues"));
			}

			LargeBytes = Buffers.GetSizeInBytes();
			Buffers.Overflow = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 1), TEXT("Test.Overflow"));
			OverflowBytes = Buffers.GetSizeInBytes() - LargeBytes;
			// No passes consume these descriptors, so the test never allocates the large buffers on the GPU.
			GraphBuilder.Execute();
		}
	);
	FlushRenderingCommands();

	TestEqual(TEXT("Absent optional buffers cost no bytes"), EmptyBytes, uint64(0));
	TestEqual(TEXT("Cluster selection includes indices and counts"), ClusterBytes, uint64(20));
	TestEqual(TEXT("Shading includes cluster buffers, shaded splats, count, and dispatch arguments"), ShadingBytes, uint64(204));
	TestEqual(TEXT("Hardware buffers include both sort pairs, gathered data, and draw arguments"), HardwareBytes, uint64(500));
	TestEqual(TEXT("Aggregate accounting remains valid above 4 GiB"), LargeBytes, (uint64(1) << 32) + 388);
	TestEqual(TEXT("Overflow flags are included in buffer accounting"), OverflowBytes, uint64(sizeof(uint32)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatRenderTileTest, "GaussianSplat.RenderContext.Tiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatRenderTileTest::RunTest(const FString& Parameters)
{
	for (const FIntRect& ViewRect : { FIntRect(13, 7, 30, 18), FIntRect(0, 0, 1, 1) })
	{
		for (const uint32 KeyMask : { 0xFFFFu, 0xFFFFFu, 0xFFFFFFu, MAX_uint32 })
		{
			for (int32 Level = 0; Level <= 2; ++Level)
			{
				const TArray<GaussianSplat::FRenderTile> Tiles = GaussianSplat::BuildRenderTiles(ViewRect, Level, KeyMask);
				TestTrue(TEXT("Topology is bounded"), Tiles.Num() <= 64);
				const int32 Dimension = 1 << Level;
				for (int32 Depth = 0; Depth < Dimension; ++Depth)
				{
					const uint32 MinKey = uint32((uint64(KeyMask) + 1) * Depth / Dimension);
					const uint32 MaxKey = uint32((uint64(KeyMask) + 1) * (Depth + 1) / Dimension - 1);
					for (const uint32 Key : { MinKey, MaxKey })
					{
						for (int32 Y = ViewRect.Min.Y; Y < ViewRect.Max.Y; ++Y)
						{
							for (int32 X = ViewRect.Min.X; X < ViewRect.Max.X; ++X)
							{
								uint32 Owners = 0;
								for (const GaussianSplat::FRenderTile& Tile : Tiles)
								{
									Owners += Tile.Rect.Contains(FIntPoint(X, Y)) && Key >= Tile.MinSortKey && Key <= Tile.MaxSortKey;
								}

								if (Owners != 1)
								{
									AddError(TEXT("Each pixel and boundary key must have exactly one owner"));
									return false;
								}
							}
						}
					}
				}

				uint32 PreviousMinKey = 0;
				for (const GaussianSplat::FRenderTile& Tile : Tiles)
				{
					TestTrue(TEXT("Tiles follow ascending sort-key order"), Tile.MinSortKey >= PreviousMinKey);
					PreviousMinKey = Tile.MinSortKey;
				}
			}
		}
	}

	TestEqual(TEXT("Empty view creates no tiles"), GaussianSplat::BuildRenderTiles(FIntRect(), 1, MAX_uint32).Num(), 0);
	TestEqual(TEXT("Budget includes shading and both sort pairs"), GaussianSplat::CalcTileSplatCapacity(399, 100, MAX_uint64, false), 9u);
	TestEqual(TEXT("Gathering shares the budget"), GaussianSplat::CalcTileSplatCapacity(639, 100, MAX_uint64, true), 9u);
	TestEqual(TEXT("Capacity covers every submitted proxy"), GaussianSplat::CalcTileSplatCapacity(MAX_uint64, 7 + 5, MAX_uint64, true), 12u);
	TestEqual(TEXT("Capacity respects the RHI buffer limit"), GaussianSplat::CalcTileSplatCapacity(MAX_uint64, 100, 9, false), 9u);
	TestEqual(TEXT("Capacity fits in 32 bits"), GaussianSplat::CalcTileSplatCapacity(MAX_uint64, MAX_uint64, MAX_uint64, false), MAX_uint32);
	TestEqual(TEXT("Sub-element budgets admit no splats"), GaussianSplat::CalcTileSplatCapacity(39, 100, MAX_uint64, false), 0u);
	return true;
}

#endif
