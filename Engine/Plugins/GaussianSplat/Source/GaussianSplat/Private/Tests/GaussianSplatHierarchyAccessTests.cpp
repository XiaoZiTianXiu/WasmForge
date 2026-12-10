// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITORONLY_DATA

#include "GaussianSplatClusterBuilder.h"
#include "GaussianSplatCustomVersion.h"
#include "GaussianSplatFormats.h"
#include "GaussianSplatLevelOfDetailBuilder.h"
#include "GaussianSplatRenderResource.h"

#include "HAL/IConsoleManager.h"
#include "IO/IoHash.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "RenderingThread.h"
#include "RHI.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace GaussianSplat::HierarchyAccessTests
{
	FGaussianSplatFormatFloat MakeSplats(int32 Count, int32 SHDegree)
	{
		FGaussianSplatFormatFloat Format;
		Format.NumSplats = Count;
		Format.SHDegree = SHDegree;
		Format.BaseData.SetNum(Count);
		const int32 SHDimension = GaussianSplatCommon::GetSHDimension(SHDegree);
		Format.SHData.SetNum(Count * SHDimension);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Format.BaseData[Index].Position = FVector3f(float(Index), float(Index % 7), float(Index % 3));
			Format.BaseData[Index].Scale = FVector3f(1.0f);
			Format.BaseData[Index].Opacity = 0.25f + float(Index % 5) * 0.1f;
			for (int32 Coefficient = 0; Coefficient < SHDimension; ++Coefficient)
			{
				Format.SHData[Index * SHDimension + Coefficient] = FVector3f(float(Index), float(Coefficient), float(Index + Coefficient));
			}
		}
		return Format;
	}

	FGaussianSplatFormatFloat MakeLegacyHierarchy(int32 SHDegree)
	{
		FGaussianSplatFormatFloat Format = MakeSplats(59, SHDegree);
		const uint32 Counts[] = { 16, 16, 1, 16, 1, 9 };
		const uint32 Levels[] = { 0, 0, 0, 1, 1, 2 };
		const uint32 Parents[] = { 3, 3, 4, 5, 5, ~0u };
		uint32 Offset = 0;
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Counts); ++Index)
		{
			FGaussianSplatCluster& Cluster = Format.Clusters.AddDefaulted_GetRef();
			Cluster.SplatOffset = Offset;
			Cluster.SplatCount = Counts[Index];
			Cluster.Level = Levels[Index];
			Cluster.ParentIndex = Parents[Index];
			Cluster.Error = float(Levels[Index]);
			GaussianSplat::ComputeClusterBounds(Format, Cluster);
			Offset += Counts[Index];
		}
		return Format;
	}

	FGaussianSplatFormatQuantized Quantize(const FGaussianSplatFormatFloat& FloatFormat)
	{
		FGaussianSplatFormatQuantized Format;
		Format.SHDegree = FloatFormat.SHDegree;
		Format.Build(FloatFormat, FloatFormat.NumSplats, GaussianSplatCommon::GetSHDimension(FloatFormat.SHDegree));
		Format.Clusters = FloatFormat.Clusters;
		return Format;
	}

	TArray<uint8> GetDerivedDataBytes(FGaussianSplatFormat& Format)
	{
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes);
		Format.DerivedDataWrite(Writer);
		return Bytes;
	}

	// Test-only alternate storage. Production builders continue to emit fine-to-coarse data.
	FGaussianSplatFormatFloat MakeCoarseFirst(const FGaussianSplatFormatFloat& Source)
	{
		TArray<FGaussianSplatFormat::FDataRange> Levels;
		verify(Source.BuildLevelTable(Levels));
		FGaussianSplatFormatFloat Result;
		Result.NumSplats = Source.NumSplats;
		Result.SHDegree = Source.SHDegree;
		const int32 SHDimension = Source.GetSHDimension();
		for (int32 Level = Levels.Num() - 1; Level >= 0; --Level)
		{
			const FGaussianSplatFormat::FDataRange& Range = Levels[Level];
			const uint32 SplatOffset = uint32(Result.BaseData.Num());
			Result.BaseData.Append(Source.BaseData.GetData() + Range.SplatOffset, Range.SplatCount);
			Result.SHData.Append(Source.SHData.GetData() + Range.SplatOffset * SHDimension, Range.SplatCount * SHDimension);
			for (uint32 Index = 0; Index < Range.ClusterCount; ++Index)
			{
				FGaussianSplatCluster Cluster = Source.Clusters[Range.ClusterOffset + Index];
				Cluster.SplatOffset = SplatOffset + Cluster.SplatOffset - Range.SplatOffset;
				if (Cluster.ParentIndex != ~0u)
				{
					const auto& ParentLevel = Levels[Level + 1];
					Cluster.ParentIndex = Source.Clusters.Num() - ParentLevel.ClusterOffset - ParentLevel.ClusterCount
						+ Cluster.ParentIndex - ParentLevel.ClusterOffset;
				}

				Result.Clusters.Add(Cluster);
			}
		}

		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatHierarchyAccessTest, "GaussianSplat.HierarchyAccess.LogicalRanges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatHierarchyAccessTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplat::HierarchyAccessTests;
	FGaussianSplatFormatFloat FineFirst = MakeLegacyHierarchy(3);
	FGaussianSplatFormatFloat CoarseFirst = MakeCoarseFirst(FineFirst);
	const TArray<uint8> OriginalBytes = GetDerivedDataBytes(FineFirst);
	TArray<FGaussianSplatFormat::FDataRange> FineLevels;
	TArray<FGaussianSplatFormat::FDataRange> CoarseLevels;
	TestTrue(TEXT("Fine-first table is valid"), FineFirst.BuildLevelTable(FineLevels));
	TestTrue(TEXT("Coarse-first table is valid"), CoarseFirst.BuildLevelTable(CoarseLevels));
	TestEqual(TEXT("Both layouts have three logical levels"), CoarseFirst.GetNumLevels(), 3);
	for (int32 Level = 0; Level < 3; ++Level)
	{
		const auto& Fine = FineLevels[Level];
		const auto& Coarse = CoarseLevels[Level];
		TestEqual(TEXT("Logical LOD counts match"), Fine.SplatCount, Coarse.SplatCount);
		TestTrue(TEXT("Logical LOD reads match"), FMemory::Memcmp(FineFirst.BaseData.GetData() + Fine.SplatOffset,
			CoarseFirst.BaseData.GetData() + Coarse.SplatOffset, Fine.SplatCount * sizeof(FGaussianSplatFormatFloat::FBaseData)) == 0);
		for (uint32 Index = 0; Index < Fine.ClusterCount; ++Index)
		{
			const auto& FineCluster = FineFirst.Clusters[Fine.ClusterOffset + Index];
			const auto& CoarseCluster = CoarseFirst.Clusters[Coarse.ClusterOffset + Index];
			for (float Threshold : { 0.0f, 0.5f, 1.0f, 1.5f, 2.0f, 10.0f })
			{
				const bool bFineSelected = Threshold >= FineCluster.Error
					&& (FineCluster.ParentIndex == ~0u || Threshold < FineFirst.Clusters[FineCluster.ParentIndex].Error);
				const bool bCoarseSelected = Threshold >= CoarseCluster.Error
					&& (CoarseCluster.ParentIndex == ~0u || Threshold < CoarseFirst.Clusters[CoarseCluster.ParentIndex].Error);
				TestEqual(TEXT("LOD selection is independent of order"), bFineSelected, bCoarseSelected);
			}
		}

		const auto FineRange = FGaussianSplatFormat::GetLODRange(FineLevels, Level, FineLevels.Num() - Level);
		const auto CoarseRange = FGaussianSplatFormat::GetLODRange(CoarseLevels, Level, CoarseLevels.Num() - Level);
		TestEqual(TEXT("Retained counts match"), FineRange.SplatCount, CoarseRange.SplatCount);
		TestEqual(TEXT("Fine-first retains a suffix"), FineRange.SplatOffset + FineRange.SplatCount, uint32(FineFirst.NumSplats));
		TestEqual(TEXT("Coarse-first retains a prefix"), CoarseRange.SplatOffset, 0u);
	}

	TestTrue(TEXT("Queries leave serialized data unchanged"), OriginalBytes == GetDerivedDataBytes(FineFirst));
	for (const auto& Levels : { FineLevels, CoarseLevels })
	{
		const auto Middle = FGaussianSplatFormat::GetLODRange(Levels, 1, 1);
		TestEqual(TEXT("Single-LOD query excludes adjacent levels"), Middle.SplatCount, 17u);
		TestEqual(TEXT("Single-LOD query preserves the splat offset"), Middle.SplatOffset, Levels[1].SplatOffset);
		TestEqual(TEXT("Single-LOD query preserves the cluster offset"), Middle.ClusterOffset, Levels[1].ClusterOffset);
		TestEqual(TEXT("Single-LOD query contains only its clusters"), Middle.ClusterCount, 2u);
		const auto FinePair = FGaussianSplatFormat::GetLODRange(Levels, 0, 2);
		TestEqual(TEXT("Bounded query excludes the coarsest level"), FinePair.SplatCount, 50u);
		TestEqual(TEXT("Bounded query contains only the selected clusters"), FinePair.ClusterCount, 5u);
		TestEqual(TEXT("Bounded query begins at the first physical splat"), FinePair.SplatOffset,
			FMath::Min(Levels[0].SplatOffset, Levels[1].SplatOffset));
		const auto Empty = FGaussianSplatFormat::GetLODRange(Levels, Levels.Num(), 0);
		TestEqual(TEXT("Empty query contains no splats"), Empty.SplatCount, 0u);
		TestEqual(TEXT("Empty query contains no clusters"), Empty.ClusterCount, 0u);
	}

	FGaussianSplatFormatFloat Invalid = FineFirst;
	Invalid.Clusters[3].Level = 0;
	TestFalse(TEXT("Discontinuous levels are rejected"), Invalid.BuildLevelTable(FineLevels));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatHierarchyRetainTest, "GaussianSplat.HierarchyAccess.RetainLevels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatHierarchyRetainTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplat::HierarchyAccessTests;
	for (bool bCoarseFirst : { false, true })
	{
		for (int32 SHDegree : { 0, 3 })
		{
			FGaussianSplatFormatFloat Source = MakeLegacyHierarchy(SHDegree);
			if (bCoarseFirst)
			{
				Source = MakeCoarseFirst(Source);
			}

			FGaussianSplatFormatQuantized QuantizedSource = Quantize(Source);
			TArray<FGaussianSplatFormat::FDataRange> Levels;
			Source.BuildLevelTable(Levels);
			for (int32 MinLOD = 0; MinLOD < Levels.Num(); ++MinLOD)
			{
				const auto Range = FGaussianSplatFormat::GetLODRange(Levels, MinLOD, Levels.Num() - MinLOD);
				FGaussianSplatFormatFloat Retained = Source;
				FGaussianSplatFormatQuantized Quantized = QuantizedSource;
				Retained.Truncate(MinLOD, SHDegree);
				Quantized.Truncate(MinLOD, SHDegree);
				TestEqual(TEXT("Only requested splats remain"), Retained.NumSplats, int32(Range.SplatCount));
				TestTrue(TEXT("Retained base records match source range"), FMemory::Memcmp(Retained.BaseData.GetData(),
					Source.BaseData.GetData() + Range.SplatOffset, Range.SplatCount * sizeof(FGaussianSplatFormatFloat::FBaseData)) == 0);
				const uint32 Stride = uint32(FGaussianSplatFormatQuantized::CalculateDataElements(1, Source.GetSHDimension()));
				TestTrue(TEXT("Retained quantized records match source range"), FMemory::Memcmp(Quantized.Data.GetData(),
					QuantizedSource.Data.GetData() + Range.SplatOffset * Stride, Range.SplatCount * Stride * sizeof(uint32)) == 0);
				TArray<FGaussianSplatFormat::FDataRange> RetainedLevels;
				TestTrue(TEXT("Retained hierarchy references are valid"), Retained.BuildLevelTable(RetainedLevels));
				TestTrue(TEXT("Retained quantized references are valid"), Quantized.BuildLevelTable(RetainedLevels));
				TestEqual(TEXT("Logical levels are rebased"), RetainedLevels.Num(), Levels.Num() - MinLOD);
				for (const auto& Cluster : Retained.Clusters)
				{
					if (Cluster.Level == 0)
					{
						TestEqual(TEXT("Finest retained level is selectable"), Cluster.Error, 0.0f);
					}
				}
			}
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatHierarchyBuildOrderTest, "GaussianSplat.HierarchyAccess.BuildOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatHierarchyBuildOrderTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplat::HierarchyAccessTests;
	for (int32 Count : { 0, 1, 16, 17, 33, 129 })
	{
		for (auto Aggregation : { EGaussianSplatAggregation::Average, EGaussianSplatAggregation::MomentPreserving })
		{
			FGaussianSplatFormatFloat Format = MakeSplats(Count, 3);
			GaussianSplat::BuildClusters(Format, Count, 16, EGaussianSplatClusterGrouping::Sequential, Format.Clusters);
			GaussianSplat::BuildLevelsOfDetail(Format, Aggregation);
			TArray<FGaussianSplatFormat::FDataRange> Levels;
			TestEqual(TEXT("Built hierarchy validates"), Format.BuildLevelTable(Levels), Count > 0);
			if (!Levels.IsEmpty())
			{
				TestEqual(TEXT("Builder still stores finest LOD first"), Levels[0].SplatOffset, 0u);
				TestEqual(TEXT("LOD0 still contains source splats"), Levels[0].SplatCount, uint32(Count));
			}
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatHierarchyResidentTest, "GaussianSplat.HierarchyAccess.ResidentRanges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FGaussianSplatHierarchyResidentTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplat::HierarchyAccessTests;
	IConsoleVariable* BudgetVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("r.GaussianSplat.Debug.MaxResourceSizeMB"));
	const int32 PreviousBudget = BudgetVariable->GetInt();
	ON_SCOPE_EXIT
	{
		BudgetVariable->SetWithCurrentPriority(PreviousBudget);
	};

	FGaussianSplatFormatFloat Built = MakeSplats(30000, 3);
	GaussianSplat::BuildClusters(Built, Built.NumSplats, 64, EGaussianSplatClusterGrouping::Sequential, Built.Clusters);
	GaussianSplat::BuildLevelsOfDetail(Built, EGaussianSplatAggregation::Average);
	for (bool bCoarseFirst : { false, true })
	{
		FGaussianSplatFormatFloat Source = bCoarseFirst ? MakeCoarseFirst(Built) : Built;
		TArray<FGaussianSplatFormat::FDataRange> Levels;
		Source.BuildLevelTable(Levels);
		for (bool bQuantized : { false, true })
		{
			const FSharedStruct Data = bQuantized ? FSharedStruct::Make(Quantize(Source)) : FSharedStruct::Make(Source);
			for (int32 BudgetMB : { 0, 1 })
			{
				BudgetVariable->SetWithCurrentPriority(BudgetMB);
				FGaussianSplatRenderResource Resource(FBox3f(FVector3f::ZeroVector, FVector3f(30000.0f)), Source.NumSplats, 30000,
					3, EGaussianSplatCoordinateSpace::LH_FRU, Data, TEXT("HierarchyAccessTest"));
				BeginInitResource(&Resource);
				FlushRenderingCommands();
				const uint64 BudgetBytes = FGaussianSplatRenderResource::GetResourceSizeLimitInBytes();
				const int32 MinLOD = Resource.GetFinestLODLevel();
				uint32 ResidentCount = 0;
				for (int32 LODLevel = 0; LODLevel < Levels.Num(); ++LODLevel)
				{
					const int32 ExpectedCount = LODLevel < MinLOD ? 0 : int32(Levels[LODLevel].SplatCount);
					TestEqual(TEXT("Logical LOD lookup reports only resident splats"), Resource.GetNumSplats(LODLevel), ExpectedCount);
					ResidentCount += uint32(Resource.GetNumSplats(LODLevel));
				}

				TestEqual(TEXT("Per-LOD counts cover the resident resource"), ResidentCount, uint32(Resource.GetNumSplats()));
				TestEqual(TEXT("Invalid LOD has no splats"), Resource.GetNumSplats(-1), 0);
				TestEqual(TEXT("Past-end LOD has no splats"), Resource.GetNumSplats(Levels.Num()), 0);
				const auto& FinestSource = Resource.GetFinestCPULODLevel();
				const auto& FinestResident = Resource.GetFinestGPULODLevel();
				TestEqual(TEXT("Resource keeps the nominal cluster capacity after budget reduction"), Resource.GetSplatsPerCluster(), 64u);
				TestEqual(TEXT("Source addresses requested logical LOD"), FinestSource.SplatOffset, Levels[MinLOD].SplatOffset);
				TestEqual(TEXT("CPU and GPU expose the same detail"), FinestSource.SplatCount, FinestResident.SplatCount);
				TestEqual(TEXT("CPU and GPU expose the same clusters"), FinestSource.ClusterCount, FinestResident.ClusterCount);
				TestEqual(TEXT("GPU finest offset reflects its own buffer"), FinestResident.SplatOffset,
					bCoarseFirst ? uint32(Resource.GetNumSplats()) - FinestResident.SplatCount : 0u);
				TestEqual(TEXT("GPU finest cluster offset reflects its own buffer"), FinestResident.ClusterOffset,
					bCoarseFirst ? Resource.GetNumClusters() - FinestResident.ClusterCount : 0u);
				TestTrue(TEXT("Resident data fits budget"), uint64(Resource.GetNumSplats()) * Resource.GetSplatStride() <= BudgetBytes);
				if (BudgetMB == 1)
				{
					TestTrue(TEXT("Restricted budget actually removes fine LODs"), MinLOD > 0);
					if (!bCoarseFirst)
					{
						TestTrue(TEXT("Source and GPU offsets are distinct after suffix upload"), FinestSource.SplatOffset != FinestResident.SplatOffset);
					}
				}
				else
				{
					TestEqual(TEXT("Unrestricted budget retains LOD0"), MinLOD, 0);
				}

				BeginReleaseResource(&Resource);
				FlushRenderingCommands();
			}
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatClusterCapacityTest, "GaussianSplat.HierarchyAccess.ClusterCapacity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)

bool FGaussianSplatClusterCapacityTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplat::HierarchyAccessTests;
	for (int32 ClusterCapacity : { 16, 64 })
	{
		FGaussianSplatFormatFloat Built = MakeSplats(129, 3);
		GaussianSplat::BuildClusters(Built, Built.NumSplats, ClusterCapacity, EGaussianSplatClusterGrouping::Sequential, Built.Clusters);
		GaussianSplat::BuildLevelsOfDetail(Built, EGaussianSplatAggregation::Average);
		for (bool bCoarseFirst : { false, true })
		{
			FGaussianSplatFormatFloat Source = bCoarseFirst ? MakeCoarseFirst(Built) : Built;
			FGaussianSplatRenderResource Resource(FBox3f(FVector3f::ZeroVector, FVector3f(129.0f)), Source.NumSplats, 129,
				3, EGaussianSplatCoordinateSpace::LH_FRU, FSharedStruct::Make(Quantize(Source)), TEXT("ClusterCapacityTest"));
			BeginInitResource(&Resource);
			FlushRenderingCommands();
			const uint32 Capacity = Resource.GetSplatsPerCluster();
			TestEqual(TEXT("Resource recovers the configured cluster capacity"), Capacity, uint32(ClusterCapacity));
			TArray<FGaussianSplatFormat::FDataRange> Levels;
			Source.BuildLevelTable(Levels);
			if (Capacity > 0)
			{
				for (const auto& Level : Levels)
				{
					for (uint32 Index = 0; Index < Level.SplatCount; ++Index)
					{
						const uint32 ClusterIndex = Level.ClusterOffset + Index / Capacity;
						const bool bValidCluster = ClusterIndex < Level.ClusterOffset + Level.ClusterCount;
						if (TestTrue(TEXT("Shared capacity addresses a cluster within the level"), bValidCluster))
						{
							const auto& Cluster = Source.Clusters[ClusterIndex];
							const uint32 SplatIndex = Level.SplatOffset + Index;
							TestTrue(TEXT("Shared capacity addresses the correct cluster, including partial roots"),
								SplatIndex >= Cluster.SplatOffset && SplatIndex < Cluster.SplatOffset + Cluster.SplatCount);
						}
					}
				}
			}

			BeginReleaseResource(&Resource);
			FlushRenderingCommands();
		}
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGaussianSplatBuildDeterminismTest, "GaussianSplat.HierarchyAccess.BuildDeterminism",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGaussianSplatBuildDeterminismTest::RunTest(const FString& Parameters)
{
	using namespace GaussianSplat::HierarchyAccessTests;
	for (int32 Count : { 0, 1, 17, 4095, 4097, 32769 })
	{
		for (int32 SHDegree = 0; SHDegree <= 3; ++SHDegree)
		{
			FGaussianSplatFormatFloat Source = MakeSplats(Count, SHDegree);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				FGaussianSplatFormatFloat::FBaseData& Splat = Source.BaseData[Index];
				Splat.Scale = FVector3f(float(Index % 11), float(Index % 7), float(Index % 3)) * 0.1f;
				Splat.Rotation = FQuat4f(FVector3f(1.0f, 2.0f, 3.0f).GetSafeNormal(), float(Index % 17) * 0.1f);
				Splat.Opacity = float(Index % 5) * 0.2f;
			}

			for (int32 ClusterSize : { 16, 64, 1024 })
			{
				for (EGaussianSplatAggregation Aggregation : { EGaussianSplatAggregation::Average, EGaussianSplatAggregation::MomentPreserving })
				{
					TArray<uint8> ExpectedHierarchy;
					TArray<uint8> ExpectedQuantized;
					for (int32 Iteration = 0; Iteration < 2; ++Iteration)
					{
						FGaussianSplatFormatFloat Built = Source;
						GaussianSplat::BuildClusters(Built, Count, ClusterSize, EGaussianSplatClusterGrouping::Sequential, Built.Clusters);
						GaussianSplat::BuildLevelsOfDetail(Built, Aggregation);
						// Existing builders leave cluster padding unspecified; compare the actual hierarchy fields.
						for (FGaussianSplatCluster& Cluster : Built.Clusters)
						{
							Cluster.Padding = 0;
						}

						FGaussianSplatFormatQuantized Quantized = Quantize(Built);
						TArray<uint8> HierarchyBytes = GetDerivedDataBytes(Built);
						TArray<uint8> QuantizedBytes = GetDerivedDataBytes(Quantized);
						if (Iteration == 0)
						{
							ExpectedHierarchy = MoveTemp(HierarchyBytes);
							ExpectedQuantized = MoveTemp(QuantizedBytes);
						}
						else
						{
							TestTrue(TEXT("Repeated builds preserve all hierarchy data"), HierarchyBytes == ExpectedHierarchy);
							TestTrue(TEXT("Repeated builds preserve quantized bytes and metadata"), QuantizedBytes == ExpectedQuantized);
						}
					}

					// Compare these digests between normal and -onethread runs, and against the serial implementation.
					AddInfo(FString::Printf(TEXT("BuildDigest Count=%d SH=%d ClusterSize=%d Mode=%d Hierarchy=%s Quantized=%s"),
						Count, SHDegree, ClusterSize, int32(Aggregation),
						*LexToString(FIoHash::HashBuffer(MakeMemoryView(ExpectedHierarchy))),
						*LexToString(FIoHash::HashBuffer(MakeMemoryView(ExpectedQuantized)))));
				}
			}
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITORONLY_DATA
