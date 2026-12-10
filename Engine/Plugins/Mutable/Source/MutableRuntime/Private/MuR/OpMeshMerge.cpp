// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/OpMeshMerge.h"

#include "MuR/MeshPrivate.h"
#include "MuR/MeshBufferUtils.h"
#include "MuR/Platform.h"
#include "MuR/MutableMath.h"
#include "MuR/OpMeshFormat.h"
#include "MuR/MutableTrace.h"
#include "MuR/MutableRuntimeModule.h"
#include "MuR/ParallelExecutionUtils.h"
#include "MuR/SkeletalMeshConversionUtils.h"

#include "Engine/SkeletalMesh.h"
#include "Rendering/MorphTargetVertexCodec.h"

#include "UObject/StrongObjectPtr.h"

#include "Algo/Count.h"

namespace UE::Mutable::Private
{
namespace OpMeshMergeMorphsInternal
{
	uint32 ComputeMorphAllocationRequirementsInDwords(TConstArrayView<uint32> MorphHeaderData)
	{
		using namespace UE::MorphTargetVertexCodec;
		
		const int32 NumBatches = MorphHeaderData.Num() / NumBatchHeaderDwords;

		if (NumBatches <= 0)
		{
			return 0;
		}

		// First Dword in the header data correspond to the Offset in Bytes. See MorphTargetVertexCodec::WriteHeader()
		const uint32 DataOffsetFirstBatchInDwords = MorphHeaderData[0] / sizeof(uint32);
		const uint32 DataOffsetLastBatchInDwords  = MorphHeaderData[(NumBatches - 1) * NumBatchHeaderDwords] / sizeof(uint32);

		// We need the last header to compute its size, this could be approximated by an upper bound.
		TConstArrayView<uint32> LastHeaderData(
				&MorphHeaderData[(NumBatches - 1) * NumBatchHeaderDwords], 
				MorphTargetVertexCodec::NumBatchHeaderDwords);
			
		FDeltaBatchHeader LastBatchHeader;
		UE::MorphTargetVertexCodec::ReadHeader(LastBatchHeader, LastHeaderData);

		check(LastBatchHeader.DataOffset == DataOffsetLastBatchInDwords * sizeof(uint32));

		return CalculateBatchDwords(LastBatchHeader) + DataOffsetLastBatchInDwords - DataOffsetFirstBatchInDwords + MorphHeaderData.Num();
	}

	void GetMorphDataOffsetAndSize(TConstArrayView<uint32> MorphHeaderData, uint32& OutDataOffset, uint32& OutDataSize)
	{
		using namespace UE::MorphTargetVertexCodec;
		
		const int32 NumBatches = MorphHeaderData.Num() / NumBatchHeaderDwords;
		if (NumBatches <= 0)
		{
			OutDataOffset = 0;
			OutDataSize = 0;
			return;
		}

		// We need the last header to compute its size, this could be approximated by an upper bound.
		TConstArrayView<uint32> LastHeaderData(
			&MorphHeaderData[(NumBatches - 1) * NumBatchHeaderDwords],
			MorphTargetVertexCodec::NumBatchHeaderDwords);

		FDeltaBatchHeader LastBatchHeader;
		UE::MorphTargetVertexCodec::ReadHeader(LastBatchHeader, LastHeaderData);

		// First Dword in the header data correspond to the Offset in Bytes. See MorphTargetVertexCodec::WriteHeader()
		const uint32 DataOffsetFirstBatchInDwords = MorphHeaderData[0] / sizeof(uint32);
		const uint32 DataOffsetLastBatchInDwords = MorphHeaderData[(NumBatches - 1) * NumBatchHeaderDwords] / sizeof(uint32);
		check(LastBatchHeader.DataOffset == DataOffsetLastBatchInDwords * sizeof(uint32));

		OutDataOffset = DataOffsetFirstBatchInDwords;
		OutDataSize = CalculateBatchDwords(LastBatchHeader) + DataOffsetLastBatchInDwords - DataOffsetFirstBatchInDwords;
	}

	void FixMorphIndicesSurfaceMetadataAndApplyFilter(FMesh& Result, int32 VertexIndexOffset, int32 SurfacesOffset, EMorphUsageFlags UsageFilter)
	{
        MUTABLE_CPUPROFILER_SCOPE(CompressedMorphs_Merge_FixMorphIndices)

		using namespace UE::MorphTargetVertexCodec;

		if (SurfacesOffset != 0)
		{
			for (TArrayView<int32> SurfacesInUse : Result.Morph.SurfacesInUsePerMorph)
			{
				for (int32& SurfaceIndex : SurfacesInUse)
				{
					SurfaceIndex += SurfacesOffset;
				}
			}
		}

		int32 NumMorphsToRemove = Algo::CountIf(Result.Morph.UsageFlagsPerMorph, 
				[UsageFilter](EMorphUsageFlags Flags) { return !EnumHasAnyFlags(Flags, UsageFilter); });

		int32 NumMorphs = Result.Morph.Names.Num();

		if (NumMorphsToRemove != 0)
		{
			// Remove batches that don't pass the filter keeping original offsets for the next pass.
			Result.Morph.NumTotalBatches = 0;
			uint32 AccumulatedDataOffsetInDwords = 0;
			for (int32 MorphIndex = 0; MorphIndex < NumMorphs; ++MorphIndex)
			{
				if (EnumHasAnyFlags(Result.Morph.UsageFlagsPerMorph[MorphIndex], UsageFilter))
				{
					int32 NumBatches = Result.Morph.BatchesPerMorph[MorphIndex];
					Result.Morph.BatchStartOffsetPerMorph[MorphIndex] = Result.Morph.NumTotalBatches;
					Result.Morph.NumTotalBatches += NumBatches;
				
					if (Result.MorphDataBuffer.Num())
					{
						FMemory::Memmove(
								Result.MorphDataBuffer.GetData() + AccumulatedDataOffsetInDwords,
								Result.MorphDataBuffer.GetData() + Result.Morph.BatchStartOffsetPerMorph[MorphIndex] * NumBatchHeaderDwords,
								NumBatches * NumBatchHeaderDwords * sizeof(uint32));

						
						AccumulatedDataOffsetInDwords += NumBatches * NumBatchHeaderDwords;
					}
				}
				else
				{
					Result.Morph.BatchesPerMorph[MorphIndex] = 0;
					Result.Morph.BatchStartOffsetPerMorph[MorphIndex] = Result.Morph.NumTotalBatches;
				}
			}

			if (Result.MorphDataBuffer.Num())
			{
				// Move the data of the remaining batches and patch the offsets.
				for (int32 MorphIndex = 0; MorphIndex < NumMorphs; ++MorphIndex)
				{
					int32 NumBatches = Result.Morph.BatchesPerMorph[MorphIndex];

					if (NumBatches == 0)
					{
						continue;
					}

					int32 BatchStartOffset = Result.Morph.BatchStartOffsetPerMorph[MorphIndex];

					int32 MorphDeltasDataBeginInBytes = Result.MorphDataBuffer[BatchStartOffset * NumBatchHeaderDwords];
					int32 OldToNewDeltaOffsetInBytes = MorphDeltasDataBeginInBytes - (AccumulatedDataOffsetInDwords * sizeof(uint32));

					check(OldToNewDeltaOffsetInBytes >= 0);

					for (int32 BatchIndex = 0; BatchIndex < NumBatches; ++BatchIndex)
					{
						Result.MorphDataBuffer[(BatchStartOffset + BatchIndex) * NumBatchHeaderDwords] -= OldToNewDeltaOffsetInBytes; 
					}
					
					int32 LastBatchDataOffsetInBytes = Result.MorphDataBuffer[(BatchStartOffset + NumBatches - 1) * NumBatchHeaderDwords];

					TArrayView<uint32> LastHeaderDataView = TArrayView<uint32>(
							&Result.MorphDataBuffer[(BatchStartOffset + NumBatches - 1) * NumBatchHeaderDwords],
							NumBatchHeaderDwords);

					FDeltaBatchHeader LastBatchHeader;
					UE::MorphTargetVertexCodec::ReadHeader(LastBatchHeader, LastHeaderDataView);

					int32 MorphDeltaDataSizeInBytes = 
						(LastBatchDataOffsetInBytes + CalculateBatchDwords(LastBatchHeader) * sizeof(uint32)) -
						(MorphDeltasDataBeginInBytes - OldToNewDeltaOffsetInBytes);

					FMemory::Memmove(
							Result.MorphDataBuffer.GetData() + AccumulatedDataOffsetInDwords,
							Result.MorphDataBuffer.GetData() + (MorphDeltasDataBeginInBytes / sizeof(uint32)),
							MorphDeltaDataSizeInBytes);	

					AccumulatedDataOffsetInDwords += MorphDeltaDataSizeInBytes / sizeof(uint32);
				}
				// Free unused data.
				Result.MorphDataBuffer.SetNum(AccumulatedDataOffsetInDwords, EAllowShrinking::Yes);
			}
		}	
		
		if (VertexIndexOffset != 0 && Result.MorphDataBuffer.Num())
		{
			for (int32 MorphIndex = 0; MorphIndex < NumMorphs; ++MorphIndex)
			{
				TArrayView<uint32> MorphHeadersDataView = TArrayView<uint32>(
						Result.MorphDataBuffer.GetData() + Result.Morph.BatchStartOffsetPerMorph[MorphIndex]*NumBatchHeaderDwords,
						Result.Morph.BatchesPerMorph[MorphIndex]*NumBatchHeaderDwords);

				int32 NumBatches = Result.Morph.BatchesPerMorph[MorphIndex];
				for (int32 BatchIndex = 0; BatchIndex < NumBatches; ++BatchIndex)
				{
					TArrayView<uint32> HeaderDataView = TArrayView<uint32>(
							MorphHeadersDataView.GetData() + BatchIndex*NumBatchHeaderDwords,
							NumBatchHeaderDwords);

					FDeltaBatchHeader BatchHeader;
					UE::MorphTargetVertexCodec::ReadHeader(BatchHeader, HeaderDataView);

					BatchHeader.IndexMin += VertexIndexOffset;

					UE::MorphTargetVertexCodec::WriteHeader(BatchHeader, HeaderDataView);
				}
			}
		}
	}

	void MergeMorphs(FMesh& Result, const FMesh& MeshA, const FMesh& MeshB, bool bMergeSurfaces, EMorphUsageFlags UsageFilter)
	{
        MUTABLE_CPUPROFILER_SCOPE(CompressedMorphs_Merge_Merge)

		using namespace UE::MorphTargetVertexCodec;
		
		// Compute memory requirements.	
		Result.Morph.Names.Reserve(MeshA.Morph.Names.Num() + MeshB.Morph.Names.Num());
		Result.Morph.Names.Append(MeshA.Morph.Names);

		TArray<int32, TInlineAllocator<128>> ResultToBMorphNameMap; 
		ResultToBMorphNameMap.Init(INDEX_NONE, MeshB.Morph.Names.Num() + MeshA.Morph.Names.Num());

		// MeshA morphs map is the identity, compute only the MorphB morphs map.
		for (int32 Index = 0; Index < MeshB.Morph.Names.Num(); ++Index)
		{
			int32 MappedIndex = Result.Morph.Names.AddUnique(MeshB.Morph.Names[Index]);
			ResultToBMorphNameMap[MappedIndex] = Index;
		}

		const int32 MeshANumMorphs = MeshA.Morph.Names.Num();
		const int32 ResultNumMorphs = Result.Morph.Names.Num();

		Result.Morph.MinimumValuePerMorph.SetNumUninitialized(ResultNumMorphs);
		Result.Morph.MaximumValuePerMorph.SetNumUninitialized(ResultNumMorphs);
		Result.Morph.BatchesPerMorph.SetNumZeroed(ResultNumMorphs);
		Result.Morph.BatchStartOffsetPerMorph.SetNum(ResultNumMorphs);
		Result.Morph.SurfacesInUsePerMorph.SetNum(ResultNumMorphs);
		Result.Morph.UsageFlagsPerMorph.Init(EMorphUsageFlags::None, ResultNumMorphs);

		// Surface in use and usages.
		{
			int32 MeshBSurfaceOffset = bMergeSurfaces ? 0 : MeshA.Surfaces.Num();
			int32 MorphIndex = 0;
			for (; MorphIndex < MeshANumMorphs; ++MorphIndex)
			{
				if (EnumHasAnyFlags(MeshA.Morph.UsageFlagsPerMorph[MorphIndex], UsageFilter))
				{
					Result.Morph.SurfacesInUsePerMorph[MorphIndex] = MeshA.Morph.SurfacesInUsePerMorph[MorphIndex];
					EnumAddFlags(Result.Morph.UsageFlagsPerMorph[MorphIndex], MeshA.Morph.UsageFlagsPerMorph[MorphIndex]);
				}

				int32 MorphIndexInB = ResultToBMorphNameMap[MorphIndex];
				if (MorphIndexInB != INDEX_NONE && EnumHasAnyFlags(MeshB.Morph.UsageFlagsPerMorph[MorphIndexInB], UsageFilter))
				{
					EnumAddFlags(Result.Morph.UsageFlagsPerMorph[MorphIndex], MeshB.Morph.UsageFlagsPerMorph[MorphIndexInB]);

					for (int32 SurfaceInUse : MeshB.Morph.SurfacesInUsePerMorph[MorphIndexInB])
					{
						SurfaceInUse += MeshBSurfaceOffset;
						Result.Morph.SurfacesInUsePerMorph[MorphIndex].AddUnique(SurfaceInUse);
					}
				}
			}

			for (; MorphIndex < ResultNumMorphs; ++MorphIndex)
			{
				int32 MorphIndexInB = ResultToBMorphNameMap[MorphIndex];
			
				if (EnumHasAnyFlags(MeshB.Morph.UsageFlagsPerMorph[MorphIndexInB], UsageFilter))
				{
					check(MorphIndexInB != INDEX_NONE);

					Result.Morph.SurfacesInUsePerMorph[MorphIndex] = MeshB.Morph.SurfacesInUsePerMorph[MorphIndexInB];
					EnumAddFlags(Result.Morph.UsageFlagsPerMorph[MorphIndex], MeshB.Morph.UsageFlagsPerMorph[MorphIndexInB]);

					if (MeshBSurfaceOffset != 0)
					{
						for (int32& SurfaceInUse : Result.Morph.SurfacesInUsePerMorph[MorphIndex])
						{
							SurfaceInUse += MeshBSurfaceOffset;
						}
					}
				}
			}
		}

		// Compute memory allocation requirements and NumBatches. 
		{
			uint32 MergedDataBufferSizeInDwords = 0; 
			Result.Morph.NumTotalBatches =  0;
			for (int32 MorphIndex = MeshA.Morph.Names.Num() - 1; MorphIndex >= 0; --MorphIndex)
			{	
				if (EnumHasAnyFlags(MeshA.Morph.UsageFlagsPerMorph[MorphIndex], UsageFilter))
				{
					int32 NumBatches = MeshA.Morph.BatchesPerMorph[MorphIndex];
					Result.Morph.NumTotalBatches += NumBatches;

					if (MeshA.MorphDataBuffer.Num())
					{
						TConstArrayView<uint32> HeadersDataView(
								MeshA.MorphDataBuffer.GetData() + MeshA.Morph.BatchStartOffsetPerMorph[MorphIndex]*NumBatchHeaderDwords,
								NumBatchHeaderDwords*NumBatches);

						MergedDataBufferSizeInDwords += ComputeMorphAllocationRequirementsInDwords(HeadersDataView);
					}
				}
			}

			for (int32 MorphIndex = MeshB.Morph.Names.Num() - 1; MorphIndex >= 0; --MorphIndex)
			{
				if (EnumHasAnyFlags(MeshB.Morph.UsageFlagsPerMorph[MorphIndex], UsageFilter))
				{
					int32 NumBatches = MeshB.Morph.BatchesPerMorph[MorphIndex];
					Result.Morph.NumTotalBatches += NumBatches;

					if (MeshB.MorphDataBuffer.Num())
					{
						TConstArrayView<uint32> HeadersDataView(
								MeshB.MorphDataBuffer.GetData() + MeshB.Morph.BatchStartOffsetPerMorph[MorphIndex]*NumBatchHeaderDwords,
								NumBatchHeaderDwords*NumBatches);

						MergedDataBufferSizeInDwords += ComputeMorphAllocationRequirementsInDwords(HeadersDataView);
					}
				}
			}

			Result.MorphDataBuffer.SetNumUninitialized(MergedDataBufferSizeInDwords);
		}

		Result.Morph.PositionPrecision = MeshA.Morph.PositionPrecision;
		Result.Morph.TangentZPrecision = MeshA.Morph.TangentZPrecision;

		// Merge headers.
		int32 BatchAccumulatedOffsetInDwords = 0;
		int32 MorphIndex = 0;
		for (; MorphIndex < MeshANumMorphs; ++MorphIndex)
		{
			Result.Morph.MaximumValuePerMorph[MorphIndex] = MeshA.Morph.MaximumValuePerMorph[MorphIndex];
			Result.Morph.MinimumValuePerMorph[MorphIndex] = MeshA.Morph.MinimumValuePerMorph[MorphIndex];
			Result.Morph.BatchStartOffsetPerMorph[MorphIndex] = BatchAccumulatedOffsetInDwords / NumBatchHeaderDwords;	
			Result.Morph.BatchesPerMorph[MorphIndex] = 0;

			if (EnumHasAnyFlags(MeshA.Morph.UsageFlagsPerMorph[MorphIndex], UsageFilter))
			{
				Result.Morph.BatchesPerMorph[MorphIndex] = MeshA.Morph.BatchesPerMorph[MorphIndex];
				if (Result.MorphDataBuffer.Num())
				{
					FMemory::Memcpy(
							Result.MorphDataBuffer.GetData() + BatchAccumulatedOffsetInDwords, 
							MeshA.MorphDataBuffer.GetData() + MeshA.Morph.BatchStartOffsetPerMorph[MorphIndex]*NumBatchHeaderDwords,
							MeshA.Morph.BatchesPerMorph[MorphIndex] * NumBatchHeaderDwords*sizeof(uint32));
					
					BatchAccumulatedOffsetInDwords += MeshA.Morph.BatchesPerMorph[MorphIndex] * NumBatchHeaderDwords;
				}
			}

			int32 MeshBMorphIndex = ResultToBMorphNameMap[MorphIndex];
			if (MeshBMorphIndex >= 0)
			{
				if (EnumHasAnyFlags(MeshB.Morph.UsageFlagsPerMorph[MeshBMorphIndex], UsageFilter))
				{
					Result.Morph.BatchesPerMorph[MorphIndex] += MeshB.Morph.BatchesPerMorph[MeshBMorphIndex];

					const FVector4f& SourceMaxValue = MeshB.Morph.MaximumValuePerMorph[MeshBMorphIndex];
					const FVector4f& SourceMinValue = MeshB.Morph.MinimumValuePerMorph[MeshBMorphIndex];

					Result.Morph.MaximumValuePerMorph[MorphIndex] = 
							SourceMaxValue.ComponentMax(Result.Morph.MaximumValuePerMorph[MorphIndex]);
					Result.Morph.MinimumValuePerMorph[MorphIndex] = 
							SourceMinValue.ComponentMin(Result.Morph.MinimumValuePerMorph[MorphIndex]);

					if (Result.MorphDataBuffer.Num())
					{
						FMemory::Memcpy(
								Result.MorphDataBuffer.GetData() + BatchAccumulatedOffsetInDwords, 
								MeshB.MorphDataBuffer.GetData() + MeshB.Morph.BatchStartOffsetPerMorph[MeshBMorphIndex]*NumBatchHeaderDwords,
								MeshB.Morph.BatchesPerMorph[MeshBMorphIndex] * NumBatchHeaderDwords*sizeof(uint32));
					
						BatchAccumulatedOffsetInDwords += MeshB.Morph.BatchesPerMorph[MeshBMorphIndex] * NumBatchHeaderDwords;
					}
				}
			}
		}

		for (; MorphIndex < ResultNumMorphs; ++MorphIndex)
		{
			int32 MeshBMorphIndex = ResultToBMorphNameMap[MorphIndex];
			
			Result.Morph.BatchesPerMorph[MorphIndex] = 0;
			Result.Morph.BatchStartOffsetPerMorph[MorphIndex] = 0;

			if (EnumHasAnyFlags(MeshB.Morph.UsageFlagsPerMorph[MeshBMorphIndex], UsageFilter))
			{
				Result.Morph.BatchesPerMorph[MorphIndex] = MeshB.Morph.BatchesPerMorph[MeshBMorphIndex]; 
				Result.Morph.BatchStartOffsetPerMorph[MorphIndex] = BatchAccumulatedOffsetInDwords / NumBatchHeaderDwords;

				Result.Morph.MaximumValuePerMorph[MorphIndex] = MeshB.Morph.MaximumValuePerMorph[MeshBMorphIndex];
				Result.Morph.MinimumValuePerMorph[MorphIndex] = MeshB.Morph.MinimumValuePerMorph[MeshBMorphIndex];

				if (Result.MorphDataBuffer.Num())
				{
					FMemory::Memcpy(
							Result.MorphDataBuffer.GetData() + BatchAccumulatedOffsetInDwords, 
							MeshB.MorphDataBuffer.GetData() + MeshB.Morph.BatchStartOffsetPerMorph[MeshBMorphIndex]*NumBatchHeaderDwords,
							MeshB.Morph.BatchesPerMorph[MeshBMorphIndex] * NumBatchHeaderDwords*sizeof(uint32));
					
					BatchAccumulatedOffsetInDwords += MeshB.Morph.BatchesPerMorph[MeshBMorphIndex] * NumBatchHeaderDwords;
				}
			}
		}

		// Merge morph data and fix up headers.

		if (Result.MorphDataBuffer.Num())
		{
			const uint32 MeshANumVertices = MeshA.GetVertexCount();

			// Add Morphs in MeshA and common morphs with MeshB.
			MorphIndex = 0;
			for (; MorphIndex < MeshANumMorphs; ++MorphIndex)
			{
				TArrayView<uint32> MorphHeadersDataView = TArrayView<uint32>(
						Result.MorphDataBuffer.GetData() + Result.Morph.BatchStartOffsetPerMorph[MorphIndex]*NumBatchHeaderDwords,
						Result.Morph.BatchesPerMorph[MorphIndex] * NumBatchHeaderDwords);

				int32 BatchIndex = 0;
				
				if (EnumHasAnyFlags(MeshA.Morph.UsageFlagsPerMorph[MorphIndex], UsageFilter))
				{
					int32 NumBatches = MeshA.Morph.BatchesPerMorph[MorphIndex];
					for ( ; BatchIndex < NumBatches; ++BatchIndex)
					{
						TArrayView<uint32> HeaderDataView = TArrayView<uint32>(
								MorphHeadersDataView.GetData() + BatchIndex*NumBatchHeaderDwords,
								NumBatchHeaderDwords);

						FDeltaBatchHeader BatchHeader;
						ReadHeader(BatchHeader, HeaderDataView);

						const int32 SourceDataOffset = BatchHeader.DataOffset;
						BatchHeader.DataOffset = BatchAccumulatedOffsetInDwords * sizeof(uint32);

						WriteHeader(BatchHeader, HeaderDataView);

						const int32 NumBatchDwords = CalculateBatchDwords(BatchHeader);
						FMemory::Memcpy(
								Result.MorphDataBuffer.GetData() + (BatchHeader.DataOffset / sizeof(uint32)),
								MeshA.MorphDataBuffer.GetData() + (SourceDataOffset / sizeof(uint32)),
								NumBatchDwords * sizeof(uint32));

						BatchAccumulatedOffsetInDwords += NumBatchDwords;
					}
				}

				int32 MeshBMorphIndex = ResultToBMorphNameMap[MorphIndex];
				if (MeshBMorphIndex >= 0)
				{
					if (EnumHasAnyFlags(MeshB.Morph.UsageFlagsPerMorph[MeshBMorphIndex], UsageFilter))
					{
						int32 NumBatches = MeshB.Morph.BatchesPerMorph[MeshBMorphIndex];

						for (int32 MeshBBatchIndex = 0; MeshBBatchIndex < NumBatches; ++MeshBBatchIndex, ++BatchIndex)
						{
							TArrayView<uint32> HeaderDataView = TArrayView<uint32>(
									MorphHeadersDataView.GetData() + BatchIndex*NumBatchHeaderDwords,
									NumBatchHeaderDwords);

							FDeltaBatchHeader BatchHeader;
							ReadHeader(BatchHeader, HeaderDataView);

							const int32 SourceDataOffset = BatchHeader.DataOffset;
							BatchHeader.DataOffset = BatchAccumulatedOffsetInDwords * sizeof(uint32);
							BatchHeader.IndexMin += MeshANumVertices;

							WriteHeader(BatchHeader, HeaderDataView);

							const int32 NumBatchDwords = CalculateBatchDwords(BatchHeader);

							check(Result.MorphDataBuffer.Num() >= BatchHeader.DataOffset / sizeof(uint32) + NumBatchDwords);
							FMemory::Memcpy(
									Result.MorphDataBuffer.GetData() + (BatchHeader.DataOffset / sizeof(uint32)),
									MeshB.MorphDataBuffer.GetData() + (SourceDataOffset / sizeof(uint32)),
									NumBatchDwords * sizeof(uint32));
							
							BatchAccumulatedOffsetInDwords += NumBatchDwords;
						}
					}
				}
			}

			// Add Morphs in MeshB that are not present in MeshA.
			for (; MorphIndex < ResultNumMorphs; ++MorphIndex)
			{
				TArrayView<uint32> MorphHeadersDataView = TArrayView<uint32>(
						Result.MorphDataBuffer.GetData() + Result.Morph.BatchStartOffsetPerMorph[MorphIndex]*NumBatchHeaderDwords,
						Result.Morph.BatchesPerMorph[MorphIndex]*NumBatchHeaderDwords);

				int32 MeshBMorphIndex = ResultToBMorphNameMap[MorphIndex];
				int32 BatchIndex = 0;
				if (EnumHasAnyFlags(MeshB.Morph.UsageFlagsPerMorph[MeshBMorphIndex], UsageFilter))
				{
					int32 NumBatches = Result.Morph.BatchesPerMorph[MorphIndex];
					for (; BatchIndex < NumBatches; ++BatchIndex)
					{
						TArrayView<uint32> HeaderDataView = TArrayView<uint32>(
								MorphHeadersDataView.GetData() + BatchIndex*NumBatchHeaderDwords,
								NumBatchHeaderDwords);

						FDeltaBatchHeader BatchHeader;
						ReadHeader(BatchHeader, HeaderDataView);

						const int32 SourceDataOffset = BatchHeader.DataOffset;
						BatchHeader.DataOffset = BatchAccumulatedOffsetInDwords * sizeof(uint32);
						BatchHeader.IndexMin += MeshANumVertices;

						WriteHeader(BatchHeader, HeaderDataView);

						const int32 NumBatchDwords = CalculateBatchDwords(BatchHeader);
					
						check(Result.MorphDataBuffer.Num() >= BatchHeader.DataOffset / sizeof(uint32) + NumBatchDwords);
						FMemory::Memcpy(
								Result.MorphDataBuffer.GetData() + (BatchHeader.DataOffset / sizeof(uint32)),
								MeshB.MorphDataBuffer.GetData() + (SourceDataOffset / sizeof(uint32)),
								NumBatchDwords * sizeof(uint32));

						BatchAccumulatedOffsetInDwords += NumBatchDwords;
					}
				}
			}

			check(BatchAccumulatedOffsetInDwords <= Result.MorphDataBuffer.Num());
		}
	}
} // namespace OpMeshMergeMorphsInternal

namespace OpMeshMergeClothInternal
{
	/** Copy cloth from MeshA. MeshB only required to for data integrity. */
	void CopyClothFirst(FMesh& Result, const FMesh& MeshA, const FMesh& MeshB)
	{
		Result.ClothSections[0].ClothingAsset = MeshA.ClothSections[0].ClothingAsset;
		Result.ClothSections[0].AssetLODIndex = MeshA.ClothSections[0].AssetLODIndex;
			
		const uint32 NumClothVerticesA = MeshA.ClothSections[0].Data.Num();
		if (!NumClothVerticesA)
		{
			return;
		}

		const int32 NumInfluences = MeshA.ClothSections[0].Data.Num() / MeshA.VertexBuffers.GetElementCount();
		const uint32 NumClothVerticesB = NumInfluences * MeshB.VertexBuffers.GetElementCount();
		
		Result.ClothSections[0].Data.Reserve(NumClothVerticesA + NumClothVerticesB);

		Result.ClothSections[0].Data.Append(MeshA.ClothSections[0].Data);
		
		// Add MeshB vertices without simulation. See FMeshToMeshVertData::SourceMeshVertIndices.
		for (uint32 VertexIndex = 0; VertexIndex < NumClothVerticesB; ++VertexIndex)
		{
			FMeshToMeshVertData& Data = Result.ClothSections[0].Data.AddZeroed_GetRef();
			Data.SourceMeshVertIndices[3] = static_cast<uint16>(0xffff);
		}
	}
	
	
	/** Copy cloth from MeshB. MeshA only required to for data integrity. */
	void CopyClothSecond(FMesh& Result, const FMesh& MeshA, const FMesh& MeshB)
	{
		Result.ClothSections[0].ClothingAsset = MeshB.ClothSections[0].ClothingAsset;
		Result.ClothSections[0].AssetLODIndex = MeshB.ClothSections[0].AssetLODIndex;

		const uint32 NumClothVerticesB = MeshB.ClothSections[0].Data.Num();
		if (!NumClothVerticesB)
		{
			return;
		}
		
		const int32 NumInfluences = MeshB.ClothSections[0].Data.Num() / MeshB.VertexBuffers.GetElementCount();
		const uint32 NumClothVerticesA =  NumInfluences * MeshA.VertexBuffers.GetElementCount();

		Result.ClothSections[0].Data.Reserve(NumClothVerticesA + NumClothVerticesB);
		
		// Add MeshA vertices without simulation. See FMeshToMeshVertData::SourceMeshVertIndices.
		for (uint32 VertexIndex = 0; VertexIndex < NumClothVerticesA; ++VertexIndex)
		{
			FMeshToMeshVertData& Data = Result.ClothSections[0].Data.AddZeroed_GetRef();
			Data.SourceMeshVertIndices[3] = static_cast<uint16>(0xffff);					
		}
		
		Result.ClothSections[0].Data.Append(MeshB.ClothSections[0].Data);
	}
} // namespace OpMeshMergeClothInternal

	void MergeSkeletons(FSkeleton& Base, const FSkeleton& Other, TArray<int32>& OutRemappedOtherBoneIndices)
	{
		const int32 NumBonesBaseBeforeMerge = Base.GetNumBones();
		const int32 NumBonesOther = Other.GetNumBones();

		OutRemappedOtherBoneIndices.SetNumUninitialized(NumBonesOther, EAllowShrinking::No);

		// Merge pSecond and build the remap array 
		for (int32 Index = 0; Index < NumBonesOther; ++Index)
		{
			OutRemappedOtherBoneIndices[Index] = Base.FindOrAddBone(Other.BoneNames[Index], Other.BoneParents[Index]);
		}

		// Remap Parent bone indices to new Skeleton
		for (int32 Index = NumBonesBaseBeforeMerge; Index < Base.BoneParents.Num(); ++Index)
		{
			int16 OtherBoneIndex = Base.BoneParents[Index];
			if (OtherBoneIndex != INDEX_NONE)
			{
				Base.BoneParents[Index] = OutRemappedOtherBoneIndices[OtherBoneIndex];
			}
		}
	}


	/**
	 * Remap the bone indices of the merged SkinWeightProfiles that come from the second mesh, the same way the bone
	 * indices of its vertices are remapped when the BoneMaps are merged. The influences of the first mesh are stored
	 * first in the merged profiles and keep their indices.
	 */
	void RemapMergedSkinWeightProfilesBoneIndices(FMesh& Result, const FMesh& First, TConstArrayView<uint16> RemappedBoneMapIndices, const bool bUse16BitBoneIndex)
	{
		MUTABLE_CPUPROFILER_SCOPE(RemapSkinWeightProfilesBones);

		for (FSkinWeightProfile& Profile : Result.SkinWeightProfiles)
		{
			// Descriptor meshes only have the metadata.
			if (Profile.BoneIDs.IsEmpty() || Profile.NumBoneInfluences == 0)
			{
				continue;
			}

			// Remapped indices may not fit in 8 bits. Use the same format as the bone indices of the vertices.
			if (bUse16BitBoneIndex && !Profile.bUse16BitBoneIndex)
			{
				const int32 NumBoneIndices = Profile.BoneIDs.Num();

				TArray<uint8> BoneIDs;
				BoneIDs.SetNumUninitialized(NumBoneIndices * 2);

				uint16* TypedBoneIDs = reinterpret_cast<uint16*>(BoneIDs.GetData());
				for (int32 Index = 0; Index < NumBoneIndices; ++Index)
				{
					TypedBoneIDs[Index] = Profile.BoneIDs[Index];
				}

				Profile.BoneIDs = MoveTemp(BoneIDs);
				Profile.bUse16BitBoneIndex = true;
			}

			// Number of bone indices of the profile that come from the first mesh.
			int32 NumFirstBoneIndices = 0;

			const FSkinWeightProfile* FirstProfile = First.SkinWeightProfiles.FindByPredicate(
				[&Profile](const FSkinWeightProfile& Other) { return Other.Name == Profile.Name; });

			if (FirstProfile && FirstProfile->NumBoneInfluences > 0)
			{
				const int32 FirstBoneIndexSize = FirstProfile->bUse16BitBoneIndex ? 2 : 1;
				const int32 NumFirstWeights = FirstProfile->BoneIDs.Num() / (FirstProfile->NumBoneInfluences * FirstBoneIndexSize);

				NumFirstBoneIndices = NumFirstWeights * Profile.NumBoneInfluences;
			}

			const int32 NumRemappedBoneMapIndices = RemappedBoneMapIndices.Num();

			if (Profile.bUse16BitBoneIndex)
			{
				uint16* BoneIDs = reinterpret_cast<uint16*>(Profile.BoneIDs.GetData());
				const int32 NumBoneIndices = Profile.BoneIDs.Num() / 2;

				for (int32 Index = NumFirstBoneIndices; Index < NumBoneIndices; ++Index)
				{
					// be defensive
					BoneIDs[Index] = BoneIDs[Index] < NumRemappedBoneMapIndices ? RemappedBoneMapIndices[BoneIDs[Index]] : 0;
				}
			}
			else
			{
				uint8* BoneIDs = Profile.BoneIDs.GetData();
				const int32 NumBoneIndices = Profile.BoneIDs.Num();

				for (int32 Index = NumFirstBoneIndices; Index < NumBoneIndices; ++Index)
				{
					// be defensive
					BoneIDs[Index] = BoneIDs[Index] < NumRemappedBoneMapIndices ? static_cast<uint8>(RemappedBoneMapIndices[BoneIDs[Index]]) : 0;
				}
			}
		}
	}


	void MeshMerge(FMesh* Result, const TManagedPtr<const FMesh>& pFirst, const TManagedPtr<const FMesh>& pSecond, bool bMergeSurfaces)
	{
		MUTABLE_CPUPROFILER_SCOPE(MeshMerge);

		// Should never happen, but fixes static analysis warnings.
		if (!(pFirst && pSecond))
		{
			return;
		}

		// Indices
		//-----------------
		if (pFirst->GetIndexBuffers().GetBufferCount() > 0)
		{
			MUTABLE_CPUPROFILER_SCOPE(Indices);

			const int32 FirstCount = pFirst->GetIndexBuffers().GetElementCount();
			const int32 SecondCount = pSecond->GetIndexBuffers().GetElementCount();

			if (pFirst->IndexBuffers.IsDescriptor() || pSecond->IndexBuffers.IsDescriptor())
			{
				EnumAddFlags(Result->IndexBuffers.Flags, EMeshBufferSetFlags::IsDescriptor);
			}
			
			Result->GetIndexBuffers().SetElementCount(FirstCount + SecondCount);

			check(pFirst->GetIndexBuffers().GetBufferCount() <= 1);
			check(pSecond->GetIndexBuffers().GetBufferCount() <= 1);
			Result->GetIndexBuffers().SetBufferCount(1);

			FMeshBuffer& ResultIndexBuffer = Result->GetIndexBuffers().Buffers[0];

			const FMeshBuffer& FirstIndexBuffer = pFirst->GetIndexBuffers().Buffers[0];
			const FMeshBuffer& SecondIndexBuffer = pSecond->GetIndexBuffers().Buffers[0];

			// Avoid unused variable warnings
			(void)FirstIndexBuffer;
			(void)SecondIndexBuffer;

			// This will be changed below if need to change the format of the index buffers.
			EMeshBufferFormat IndexBufferFormat = EMeshBufferFormat::None;

			if (FirstCount && SecondCount)
			{
				check(!FirstIndexBuffer.Channels.IsEmpty());
				check(!SecondIndexBuffer.Channels.IsEmpty());

				// We need to know the total number of vertices in case we need to adjust the index buffer format.
				const uint64 TotalVertexCount = pFirst->GetVertexBuffers().GetElementCount() + pSecond->GetVertexBuffers().GetElementCount();
				const uint64 MaxValueBits = GetMeshFormatData(pFirst->GetIndexBuffers().Buffers[0].Channels[0].Format).MaxValueBits;
				const uint64 MaxSupportedVertices = uint64(1) << MaxValueBits;
				
				if (TotalVertexCount > MaxSupportedVertices)
				{
					IndexBufferFormat = TotalVertexCount > MAX_uint16 ? EMeshBufferFormat::UInt32 : EMeshBufferFormat::UInt16;
				}
				else if (GetMeshFormatData(pSecond->GetIndexBuffers().Buffers[0].Channels[0].Format).MaxValueBits <= MaxValueBits)
				{
					IndexBufferFormat = pFirst->GetIndexBuffers().Buffers[0].Channels[0].Format;
				}
				else
				{
					IndexBufferFormat = pSecond->GetIndexBuffers().Buffers[0].Channels[0].Format;
				}
			}
			
			if (IndexBufferFormat != EMeshBufferFormat::None)
			{
				// We only support vertex indices in case of having to change the format.
				check(FirstIndexBuffer.Channels.Num() == 1);

				ResultIndexBuffer.Channels.SetNum(1);
				ResultIndexBuffer.Channels[0].Semantic = EMeshBufferSemantic::VertexIndex;
				ResultIndexBuffer.Channels[0].Format = IndexBufferFormat;
				ResultIndexBuffer.Channels[0].ComponentCount = 1;
				ResultIndexBuffer.Channels[0].SemanticIndex = 0;
				ResultIndexBuffer.Channels[0].Offset = 0;
				ResultIndexBuffer.ElementSize = GetMeshFormatData(IndexBufferFormat).SizeInBytes;
			}
			else if (FirstCount)
			{
				ResultIndexBuffer.Channels = FirstIndexBuffer.Channels;
				ResultIndexBuffer.ElementSize = FirstIndexBuffer.ElementSize;
			}
			else if (SecondCount)
			{
				ResultIndexBuffer.Channels = SecondIndexBuffer.Channels;
				ResultIndexBuffer.ElementSize = SecondIndexBuffer.ElementSize;
			}


			check(ResultIndexBuffer.Channels.Num() == 1);
			check(ResultIndexBuffer.Channels[0].Semantic == EMeshBufferSemantic::VertexIndex);

			if (!Result->IndexBuffers.IsDescriptor())
			{

				ResultIndexBuffer.Data.SetNum(ResultIndexBuffer.ElementSize * (FirstCount + SecondCount));
			
				if (!ResultIndexBuffer.Data.IsEmpty())
				{
					if (FirstCount)
					{
						if (IndexBufferFormat == EMeshBufferFormat::None
							|| IndexBufferFormat == FirstIndexBuffer.Channels[0].Format)
						{
							FMemory::Memcpy(&ResultIndexBuffer.Data[0],
								&FirstIndexBuffer.Data[0],
								FirstIndexBuffer.ElementSize * FirstCount);
						}
						else
						{
							// Conversion required
							const uint8_t* pSource = &FirstIndexBuffer.Data[0];
							uint8_t* pDest = &ResultIndexBuffer.Data[0];
							switch (IndexBufferFormat)
							{
							case EMeshBufferFormat::UInt32:
							{
								switch (FirstIndexBuffer.Channels[0].Format)
								{
								case EMeshBufferFormat::UInt16:
								{
									for (int32 v = 0; v < FirstCount; ++v)
									{
										*(uint32_t*)pDest = *(const uint16*)pSource;
										pSource += FirstIndexBuffer.ElementSize;
										pDest += ResultIndexBuffer.ElementSize;
									}
									break;
								}

								case EMeshBufferFormat::UInt8:
								{
									for (int32 v = 0; v < FirstCount; ++v)
									{
										*(uint32_t*)pDest = *(const uint8_t*)pSource;
										pSource += FirstIndexBuffer.ElementSize;
										pDest += ResultIndexBuffer.ElementSize;
									}
									break;
								}

								default:
									checkf(false, TEXT("Format not supported."));
									break;
								}
								break;
							}

							case EMeshBufferFormat::UInt16:
							{
								switch (FirstIndexBuffer.Channels[0].Format)
								{

								case EMeshBufferFormat::UInt8:
								{
									for (int32 v = 0; v < FirstCount; ++v)
									{
										*(uint16*)pDest = *(const uint8_t*)pSource;
										pSource += FirstIndexBuffer.ElementSize;
										pDest += ResultIndexBuffer.ElementSize;
									}
									break;
								}

								default:
									checkf(false, TEXT("Format not supported."));
									break;
								}
								break;
							}

							default:
								checkf(false, TEXT("Format not supported."));
								break;
							}
						}
					}

					if (SecondCount)
					{
						const uint8_t* pSource = &SecondIndexBuffer.Data[0];
						uint8_t* pDest = &ResultIndexBuffer.Data[ResultIndexBuffer.ElementSize * FirstCount];

						uint32_t firstVertexCount = pFirst->GetVertexBuffers().GetElementCount();

						if (IndexBufferFormat == EMeshBufferFormat::None
							|| IndexBufferFormat == SecondIndexBuffer.Channels[0].Format)
						{
							switch (SecondIndexBuffer.Channels[0].Format)
							{
							case EMeshBufferFormat::Int32:
							case EMeshBufferFormat::UInt32:
							case EMeshBufferFormat::NInt32:
							case EMeshBufferFormat::NUInt32:
							{
								for (int32 v = 0; v < SecondCount; ++v)
								{
									*(uint32_t*)pDest = firstVertexCount + *(const uint32_t*)pSource;
									pSource += SecondIndexBuffer.ElementSize;
									pDest += ResultIndexBuffer.ElementSize;
								}
								break;
							}

							case EMeshBufferFormat::Int16:
							case EMeshBufferFormat::UInt16:
							case EMeshBufferFormat::NInt16:
							case EMeshBufferFormat::NUInt16:
							{
								for (int32 v = 0; v < SecondCount; ++v)
								{
									*(uint16*)pDest = uint16(firstVertexCount) + *(const uint16*)pSource;
									pSource += SecondIndexBuffer.ElementSize;
									pDest += ResultIndexBuffer.ElementSize;
								}
								break;
							}

							case EMeshBufferFormat::Int8:
							case EMeshBufferFormat::UInt8:
							case EMeshBufferFormat::NInt8:
							case EMeshBufferFormat::NUInt8:
							{
								for (int32 v = 0; v < SecondCount; ++v)
								{
									*(uint8_t*)pDest = uint8_t(firstVertexCount) + *(const uint8_t*)pSource;
									pSource += SecondIndexBuffer.ElementSize;
									pDest += ResultIndexBuffer.ElementSize;
								}
								break;
							}

							default:
								checkf(false, TEXT("Format not supported."));
								break;
							}
						}
						else
						{
							// Format conversion required
							switch (IndexBufferFormat)
							{

							case EMeshBufferFormat::UInt32:
							{
								switch (SecondIndexBuffer.Channels[0].Format)
								{
								case EMeshBufferFormat::Int16:
								case EMeshBufferFormat::UInt16:
								case EMeshBufferFormat::NInt16:
								case EMeshBufferFormat::NUInt16:
								{
									for (int32 v = 0; v < SecondCount; ++v)
									{
										*(uint32_t*)pDest = uint32_t(firstVertexCount) + *(const uint16*)pSource;
										pSource += SecondIndexBuffer.ElementSize;
										pDest += ResultIndexBuffer.ElementSize;
									}
									break;
								}

								case EMeshBufferFormat::Int8:
								case EMeshBufferFormat::UInt8:
								case EMeshBufferFormat::NInt8:
								case EMeshBufferFormat::NUInt8:
								{
									for (int32 v = 0; v < SecondCount; ++v)
									{
										*(uint32_t*)pDest = uint32_t(firstVertexCount) + *(const uint8_t*)pSource;
										pSource += SecondIndexBuffer.ElementSize;
										pDest += ResultIndexBuffer.ElementSize;
									}
									break;
								}

								default:
									checkf(false, TEXT("Format not supported."));
									break;
								}

								break;
							}

							case EMeshBufferFormat::UInt16:
							{
								switch (SecondIndexBuffer.Channels[0].Format)
								{
								case EMeshBufferFormat::Int8:
								case EMeshBufferFormat::UInt8:
								case EMeshBufferFormat::NInt8:
								case EMeshBufferFormat::NUInt8:
								{
									for (int32 v = 0; v < SecondCount; ++v)
									{
										*(uint16*)pDest = uint16(firstVertexCount) + *(const uint8_t*)pSource;
										pSource += SecondIndexBuffer.ElementSize;
										pDest += ResultIndexBuffer.ElementSize;
									}
									break;
								}

								default:
									checkf(false, TEXT("Format not supported."));
									break;
								}

								break;
							}

							default:
								checkf(false, TEXT("Format not supported."));
								break;

							}
						}
					}
				}
			}
		}


		// Layouts
		//-----------------
		{
			MUTABLE_CPUPROFILER_SCOPE(Layouts);

			int32 ResultLayoutCount = FMath::Max(pFirst->Layouts.Num(),pSecond->Layouts.Num());
			Result->Layouts.SetNum(ResultLayoutCount);
			for (int32 LayoutIndex = 0; LayoutIndex < ResultLayoutCount; ++LayoutIndex)
			{
				TManagedPtr<FLayout> pR;
				
				if (LayoutIndex < pFirst->Layouts.Num())
				{
					const FLayout* pF = pFirst->Layouts[LayoutIndex].Get();
					pR = pF->Clone();
				}

				if (LayoutIndex < pSecond->Layouts.Num())
				{
					const FLayout* pS = pSecond->Layouts[LayoutIndex].Get();
					if (!pR)
					{
						pR = pS->Clone();
					}
					else
					{
						pR->Blocks.Append(pS->Blocks);
					}
				}

				Result->Layouts[LayoutIndex] = pR;
			}
		}


		// Skeleton
		//---------------------------

		// Add SkeletonObjects
		Result->SkeletonIds = pFirst->SkeletonIds;
		Result->SkeletonObjects = pFirst->SkeletonObjects;

		for (PASSTHROUGH_ID SkeletonId : pSecond->SkeletonIds)
		{
			Result->SkeletonIds.AddUnique(SkeletonId);
		}

		for (const UE::Tasks::TTask<TStrongObjectPtr<USkeleton>>& SkeletonObject : pSecond->SkeletonObjects)
		{
			Result->SkeletonObjects.AddUnique(SkeletonObject);
		}

		TManagedPtr<const FSkeleton> FirstSkeleton = pFirst->GetSkeleton();
		TManagedPtr<const FSkeleton> SecondSkeleton = pSecond->GetSkeleton();

		// Do they have the same skeleton?
		bool bMergeSkeletons = FirstSkeleton != SecondSkeleton;

		// Are they different skeletons but with the same data?
		if (bMergeSkeletons && FirstSkeleton && SecondSkeleton)
		{
			bMergeSkeletons = !(*FirstSkeleton == *SecondSkeleton);
		}

		TArray<int32> RemappedSecondBoneIndices;

		if (bMergeSkeletons)
		{
			MUTABLE_CPUPROFILER_SCOPE(MergeSkeleton);

			TManagedPtr<FSkeleton> ResultSkeleton = FirstSkeleton ? FirstSkeleton->Clone() : MakeManaged<FSkeleton>();
			Result->SetSkeleton(ResultSkeleton);

			MergeSkeletons(*ResultSkeleton.Get(), *SecondSkeleton.Get(), RemappedSecondBoneIndices);
		}
		else
		{
			Result->SetSkeleton(FirstSkeleton);

			const int32 NumBonesFirst = FirstSkeleton ? FirstSkeleton->GetNumBones() : 0;
			RemappedSecondBoneIndices.SetNumUninitialized(NumBonesFirst);
			for (int32 Index = 0; Index < NumBonesFirst; ++Index)
			{
				RemappedSecondBoneIndices[Index] = Index;
			}
		}


		// Surfaces
		//---------------------------
		
		// Remap bone indices if we merge surfaces since bonemaps will be merged too.
		bool bRemapBoneIndices = false;
		TArray<uint16> RemappedBoneMapIndices;

		const int32 NumBonesInSecondBoneMap = pSecond->BoneMap.Num();

		// Used to know the format of the bone index buffer
		uint32 MaxNumBonesInBoneMaps = 0;

		{
			MUTABLE_CPUPROFILER_SCOPE(Surfaces);
			
			const int32 NumFirstBonesInBoneMap = pFirst->BoneMap.Num();
			Result->BoneMap = pFirst->BoneMap;

			// Copy BoneMap to remap bones when merging skeletons
			TArray<FBoneIdOrIndex> SecondBoneMap = pSecond->BoneMap;

			if (bMergeSkeletons)
			{
				// Remap BoneMap to new skeleton
				for (int32 BoneIndex = 0; BoneIndex < NumBonesInSecondBoneMap; ++BoneIndex)
				{
					SecondBoneMap[BoneIndex].Index = RemappedSecondBoneIndices[SecondBoneMap[BoneIndex].Index];
				}
			}

			if (bMergeSurfaces)
			{
				// Merge BoneMaps
				RemappedBoneMapIndices.Reserve(NumBonesInSecondBoneMap);

				for (uint16 Index = 0; Index < NumBonesInSecondBoneMap; ++Index)
				{
					const int32 BoneMapIndex = Result->BoneMap.AddUnique(SecondBoneMap[Index]);
					RemappedBoneMapIndices.Add(BoneMapIndex);

					bRemapBoneIndices = bRemapBoneIndices || BoneMapIndex != Index;
				}

				FMeshSurface& NewSurface = Result->Surfaces.AddDefaulted_GetRef();
				Result->ClothSections.AddDefaulted();
				NewSurface.BoneMapCount = Result->BoneMap.Num();

				// A render section has a single recompute tangents mask channel. The first surface that recomputes tangents with one sets it.
				int32 NumFirstSubMeshes = 0;
				for (const FMeshSurface& Surf : pFirst->Surfaces)
				{
					NewSurface.SubMeshes.Append(Surf.SubMeshes);
					NumFirstSubMeshes += Surf.SubMeshes.Num();
					NewSurface.bCastShadow |= Surf.bCastShadow;
					NewSurface.bRecomputeTangent |= Surf.bRecomputeTangent;

					if (Surf.bRecomputeTangent && NewSurface.RecomputeTangentsVertexMaskChannel == ERecomputeTangentsVertexMaskChannel::None)
					{
						NewSurface.RecomputeTangentsVertexMaskChannel = Surf.RecomputeTangentsVertexMaskChannel;
					}
				}

				for (const FMeshSurface& Surf : pSecond->Surfaces)
				{
					NewSurface.SubMeshes.Append(Surf.SubMeshes);
					NewSurface.bCastShadow |= Surf.bCastShadow;
					NewSurface.bRecomputeTangent |= Surf.bRecomputeTangent;

					if (Surf.bRecomputeTangent && NewSurface.RecomputeTangentsVertexMaskChannel == ERecomputeTangentsVertexMaskChannel::None)
					{
						NewSurface.RecomputeTangentsVertexMaskChannel = Surf.RecomputeTangentsVertexMaskChannel;
					}
				}


				// Fix surface Submesh ranges.
				if (NumFirstSubMeshes > 0)
				{
					const int32 NumResultSubMeshes = NewSurface.SubMeshes.Num();
				
					const FSurfaceSubMesh LastFromFirstMesh = pFirst->Surfaces.Last().SubMeshes.Last();
	
					for (int32 SecondSubMeshIndex = NumFirstSubMeshes; SecondSubMeshIndex < NumResultSubMeshes; ++SecondSubMeshIndex)
					{
						NewSurface.SubMeshes[SecondSubMeshIndex].VertexBegin += LastFromFirstMesh.VertexEnd;	
						NewSurface.SubMeshes[SecondSubMeshIndex].VertexEnd += LastFromFirstMesh.VertexEnd;	
						NewSurface.SubMeshes[SecondSubMeshIndex].IndexBegin += LastFromFirstMesh.IndexEnd;	
						NewSurface.SubMeshes[SecondSubMeshIndex].IndexEnd += LastFromFirstMesh.IndexEnd;	
					}
				}
			}
			else
			{
				// Add the BoneMap of the second mesh
				Result->BoneMap.Append(SecondBoneMap);

				// Add pFirst surfaces
				Result->Surfaces.Reserve(pFirst->Surfaces.Num() + pSecond->Surfaces.Num());
				Result->Surfaces.Append(pFirst->Surfaces);
				
				const int32 FirstVertexEnd = pFirst->GetVertexCount();
				const int32 FirstIndexEnd = pFirst->GetIndexCount();

				for (int32 SurfaceIndex = 0; SurfaceIndex < pSecond->Surfaces.Num(); ++SurfaceIndex)
				{
					FMeshSurface& NewSurface = Result->Surfaces.Add_GetRef(pSecond->Surfaces[SurfaceIndex]);

					for (FSurfaceSubMesh& SubMesh : NewSurface.SubMeshes)
					{
						SubMesh.VertexBegin += FirstVertexEnd;
						SubMesh.VertexEnd += FirstVertexEnd;
						SubMesh.IndexBegin += FirstIndexEnd;
						SubMesh.IndexEnd += FirstIndexEnd;
					}

					NewSurface.BoneMapIndex += NumFirstBonesInBoneMap;
				}

				Result->ClothSections.SetNum(Result->Surfaces.Num());
			}

			for (const FMeshSurface& Surface : Result->Surfaces)
			{
				MaxNumBonesInBoneMaps = FMath::Max(MaxNumBonesInBoneMaps, Surface.BoneMapCount);
			}

			Result->BoneMap.Shrink();
		}


		// Pose
		//---------------------------
		if (TManagedPtr<const FSkeleton> ResultSkeleton = Result->GetSkeleton())
		{
			MUTABLE_CPUPROFILER_SCOPE(Pose);

			Result->BonePoses.Reserve(ResultSkeleton->BoneNames.Num());

			// Copy poses from the first mesh
			Result->BonePoses = pFirst->BonePoses;

			// Add or override bone poses
			for (const FMesh::FBonePose& SecondBonePose : pSecond->BonePoses)
			{
				const int32 RemappedBoneIndex = RemappedSecondBoneIndices[SecondBonePose.BoneId.Index];
				const int32 ResultBonePoseIndex = Result->FindBonePoseByBoneIndex(RemappedBoneIndex);

				if (ResultBonePoseIndex != INDEX_NONE)
				{
					FMesh::FBonePose& ResultBonePose = Result->BonePoses[ResultBonePoseIndex];

					// TODO: Not sure how to tune this priority, review it.
					// For now use a similar strategy as before. 
					auto ComputeBoneMergePriority = [](const FMesh::FBonePose& BonePose)
					{
						return (EnumHasAnyFlags(BonePose.BoneUsageFlags, EBoneUsageFlags::Skinning) ? 1 : 0) +
							(EnumHasAnyFlags(BonePose.BoneUsageFlags, EBoneUsageFlags::Reshaped) ? 1 : 0);
					};

					const int32 ResultBonePriority = ComputeBoneMergePriority(ResultBonePose);
					const int32 SecondBonePriority = ComputeBoneMergePriority(SecondBonePose);

					if (ResultBonePriority < SecondBonePriority ||
						(ResultBonePriority == SecondBonePriority && ResultBonePose.BonePosePriority < SecondBonePose.BonePosePriority))
					{
						//ResultBonePose.BoneName = SecondBonePose.BoneName;
						ResultBonePose.BoneTransform = SecondBonePose.BoneTransform;
						ResultBonePose.BonePosePriority = SecondBonePose.BonePosePriority;

						// Merge usage flags
						EnumAddFlags(ResultBonePose.BoneUsageFlags, SecondBonePose.BoneUsageFlags);
					}
				}
				else
				{
					FMesh::FBonePose NewPose = SecondBonePose;
					NewPose.BoneId.Index = RemappedBoneIndex;
					Result->BonePoses.Add(NewPose);
				}
			}

			Result->BonePoses.Shrink();
		}


		// Sockets
		//---------------------------
		{
			// Copy sockets from the first mesh
			Result->Sockets = pFirst->Sockets;

			for (const FMeshSocket& Socket : pSecond->Sockets)
			{
				FMeshSocket* Found = Result->Sockets.FindByPredicate(
					[SocketName = Socket.SocketName](const FMeshSocket& OtherSocket) { return OtherSocket.SocketName == SocketName; });

				if (!Found)
				{
					Result->Sockets.Add(Socket);
				}
				else if (Found->Priority < Socket.Priority)
				{
					*Found = Socket;
				}
			}
		}


		// PhysicsBodies
		//---------------------------
		{
			MUTABLE_CPUPROFILER_SCOPE(PhysicsBodies);
			
			// Append PhysicsAssets
			Result->PhysicsAssetIds = pFirst->PhysicsAssetIds;
			Result->PhysicsAssets = pFirst->PhysicsAssets;

			for (PASSTHROUGH_ID PhysicsAssetId : pSecond->PhysicsAssetIds)
			{
				Result->PhysicsAssetIds.AddUnique(PhysicsAssetId);
			}

			for (const UE::Tasks::TTask<TStrongObjectPtr<UPhysicsAsset>>& PhysicsAsset : pSecond->PhysicsAssets)
			{
				Result->PhysicsAssets.AddUnique(PhysicsAsset);
			}

			// Appends InPhysicsBody to OutPhysicsBody removing Bodies that are equal and their properties are identical.
			auto AppendPhysicsBodiesUnique = [](FPhysicsBody& OutPhysicsBody, const FPhysicsBody& InPhysicsBody) -> bool
			{
				TArray<FName>& OutBones = OutPhysicsBody.BodiesBoneNames;
				TArray<FPhysicsBodyAggregate>& OutBodies = OutPhysicsBody.Bodies;

				const TArray<FName>& InBones = InPhysicsBody.BodiesBoneNames;
				const TArray<FPhysicsBodyAggregate>& InBodies = InPhysicsBody.Bodies;

				const int32 InBodyCount = InPhysicsBody.GetBodyCount();
				const int32 OutBodyCount = OutPhysicsBody.GetBodyCount();

				bool bModified = false;

				for (int32 InBodyIndex = 0; InBodyIndex < InBodyCount; ++InBodyIndex)
				{
					const int32 FoundIndex = OutBones.Find(InBones[InBodyIndex]);

					if (FoundIndex == INDEX_NONE)
					{
						OutBones.Add(InBones[InBodyIndex]);
						OutBodies.Add(InBodies[InBodyIndex]);

						bModified |= true;

						continue;
					}

					for (const FSphereBody& Body : InBodies[InBodyIndex].Spheres)
					{
						const int32 NumBeforeAddition = OutBodies[FoundIndex].Spheres.Num();
						bModified |= NumBeforeAddition == OutBodies[FoundIndex].Spheres.AddUnique(Body);
					}

					for (const FBoxBody& Body : InBodies[InBodyIndex].Boxes)
					{
						const int32 NumBeforeAddition = OutBodies[FoundIndex].Boxes.Num();
						bModified |= NumBeforeAddition == OutBodies[FoundIndex].Boxes.AddUnique(Body);
					}

					for (const FSphylBody& Body : InBodies[InBodyIndex].Sphyls)
					{
						const int32 NumBeforeAddition = OutBodies[FoundIndex].Sphyls.Num();
						bModified |= NumBeforeAddition == OutBodies[FoundIndex].Sphyls.AddUnique(Body);
					}

					for (const FTaperedCapsuleBody& Body : InBodies[InBodyIndex].TaperedCapsules)
					{
						const int32 NumBeforeAddition = OutBodies[FoundIndex].TaperedCapsules.Num();
						bModified |= NumBeforeAddition == OutBodies[FoundIndex].TaperedCapsules.AddUnique(Body);
					}

					for (const FConvexBody& Body : InBodies[InBodyIndex].Convex)
					{
						const int32 NumBeforeAddition = OutBodies[FoundIndex].Convex.Num();
						bModified |= NumBeforeAddition == OutBodies[FoundIndex].Convex.AddUnique(Body);
					}
				}

				return bModified;
			};

			TTuple<TManagedPtr<const FPhysicsBody>, bool> SharedResultPhysicsBody = Invoke([&]()
				-> TTuple<TManagedPtr<const FPhysicsBody>, bool>
			{
				if (pFirst->GetPhysicsBody() == pSecond->GetPhysicsBody())
				{
					return MakeTuple(pFirst->GetPhysicsBody(), true);
				}

				if (pFirst->GetPhysicsBody() && !pSecond->GetPhysicsBody())
				{
					return MakeTuple(pFirst->GetPhysicsBody(), true);
				}

				if (!pFirst->GetPhysicsBody() && pSecond->GetPhysicsBody())
				{
					return MakeTuple(pSecond->GetPhysicsBody(), true);
				}

				return MakeTuple(nullptr, false);
			});

			if (SharedResultPhysicsBody.Get<1>())
			{
				// Only one or non of the meshes has physics, share the result.
				Result->SetPhysicsBody(SharedResultPhysicsBody.Get<0>());
			}
			else
			{
				check(pFirst->GetPhysicsBody() && pSecond->GetPhysicsBody());

				TManagedPtr<FPhysicsBody> MergedResultPhysicsBody = pFirst->GetPhysicsBody()->Clone();

				MergedResultPhysicsBody->bBodiesModified =
					AppendPhysicsBodiesUnique(*MergedResultPhysicsBody, *pSecond->GetPhysicsBody()) ||
					pFirst->GetPhysicsBody()->bBodiesModified || pSecond->GetPhysicsBody()->bBodiesModified;

				Result->SetPhysicsBody(MergedResultPhysicsBody);
			}
			}

		// This affects both vertex IDs and layout block ids.
		bool bNeedsExplicitIds = pFirst->MeshIDPrefix != pSecond->MeshIDPrefix;

		// These two extra checks are necessary for corner cases of meshes merging with fragments of themselves that
		// undergo different operations.
		if (!bNeedsExplicitIds)
		{
			UntypedMeshBufferIteratorConst FirstIDs(pFirst->VertexBuffers, EMeshBufferSemantic::VertexIndex, 0);
			UntypedMeshBufferIteratorConst SecondIDs(pSecond->VertexBuffers, EMeshBufferSemantic::VertexIndex, 0);
			bNeedsExplicitIds = FirstIDs.GetFormat() != SecondIDs.GetFormat();
		}
		if (!bNeedsExplicitIds)
		{
			UntypedMeshBufferIteratorConst FirstIDs(pFirst->VertexBuffers, EMeshBufferSemantic::LayoutBlock, 0);
			UntypedMeshBufferIteratorConst SecondIDs(pSecond->VertexBuffers, EMeshBufferSemantic::LayoutBlock, 0);
			bNeedsExplicitIds = FirstIDs.GetFormat() != SecondIDs.GetFormat();
		}

		if (!bNeedsExplicitIds)
		{
			// This is needed in case a mesh merges with itself.
			Result->MeshIDPrefix = pFirst->MeshIDPrefix;
		}

		// Vertices
		//-----------------
		{
            MUTABLE_CPUPROFILER_SCOPE(Vertices);

			const int32 FirstBufferCount = pFirst->VertexBuffers.Buffers.Num();
			const int32 SecondBufferCount = pSecond->VertexBuffers.Buffers.Num();
			const int32 FirstVertexCount = pFirst->GetVertexBuffers().GetElementCount();
			const int32 SecondVertexCount = pSecond->GetVertexBuffers().GetElementCount();

			// Check if the format of the BoneIndex buffer has to change
			bool bChangeBoneIndicesFormat = false;
			EMeshBufferFormat BoneIndexFormat = MaxNumBonesInBoneMaps > MAX_uint8 ? EMeshBufferFormat::UInt16 : EMeshBufferFormat::UInt8;
			bChangeBoneIndicesFormat = pFirst->GetVertexBuffers().HasAnySemanticWithDifferentFormat(EMeshBufferSemantic::BoneIndices, BoneIndexFormat);
			if (!bChangeBoneIndicesFormat)
			{
				bChangeBoneIndicesFormat = pSecond->GetVertexBuffers().HasAnySemanticWithDifferentFormat(EMeshBufferSemantic::BoneIndices, BoneIndexFormat);
			}

			// Step 1: Set up the initial vertex buffer structure of the result mesh.
			//-----------------------------------------------------------------------
			{
				MUTABLE_CPUPROFILER_SCOPE(ResultFormatSetup);

				// Start with the structure of the first mesh
				Result->GetVertexBuffers().SetBufferCount(FirstBufferCount);
				for (int32 BufferIndex = 0; BufferIndex < FirstBufferCount; ++BufferIndex)
				{
					Result->VertexBuffers.Buffers[BufferIndex].Channels = pFirst->VertexBuffers.Buffers[BufferIndex].Channels;
					Result->VertexBuffers.Buffers[BufferIndex].ElementSize = pFirst->VertexBuffers.Buffers[BufferIndex].ElementSize;
				}

				// See if we need to add additional buffers from the second mesh (like vertex colors or additional UV Channels)
				// This is a bit ad-hoc: we only add buffers containing all new channels
				for (const FMeshBuffer& SecondBuf : pSecond->GetVertexBuffers().Buffers)
				{
					bool bSomeChannel = false;
					bool bAllNewChannels = true;
					for (const FMeshBufferChannel& SecondChan : SecondBuf.Channels)
					{
						// Skip system buffers
						if (SecondChan.Semantic == EMeshBufferSemantic::VertexIndex
							||
							SecondChan.Semantic == EMeshBufferSemantic::LayoutBlock)
						{
							continue;
						}

						bSomeChannel = true;

						int32 FoundBuffer = -1;
						int32 FoundChannel = -1;
						pFirst->GetVertexBuffers().FindChannel(SecondChan.Semantic, SecondChan.SemanticIndex, &FoundBuffer, &FoundChannel);
						if (FoundBuffer >= 0)
						{
							// There's at least one channel that already exists in the first mesh. Don't add the buffer.
							bAllNewChannels = false;
							continue;
						}

						// If there are additional UV channels try to add them
						if (!bAllNewChannels && SecondChan.Semantic == EMeshBufferSemantic::TexCoords
							&&
							SecondChan.SemanticIndex > 0)
						{
							// Add additional UV channels if the previous one is found.
							FMeshBufferSet& ResultVertexBuffers = Result->GetVertexBuffers();
							ResultVertexBuffers.FindChannel(EMeshBufferSemantic::TexCoords, SecondChan.SemanticIndex - 1, &FoundBuffer, &FoundChannel);

							if (FoundBuffer >= 0)
							{
								FMeshBuffer& Buffer = ResultVertexBuffers.Buffers[FoundBuffer];
								Buffer.Channels.Insert(SecondChan, FoundChannel + 1);

								ResultVertexBuffers.UpdateOffsets(FoundBuffer);
							}
						}
					}

					if (bSomeChannel && bAllNewChannels)
					{
						int32 NewBufferIndex = Result->GetVertexBuffers().Buffers.Emplace();
						Result->VertexBuffers.Buffers[NewBufferIndex].Channels = SecondBuf.Channels;
						Result->VertexBuffers.Buffers[NewBufferIndex].ElementSize = SecondBuf.ElementSize;
					}
				}

				// See if we need to enlarge the components of any of the result channels
				int32 ResultBufferCount = Result->GetVertexBuffers().GetBufferCount();
				for (int32 BufferIndex = 0; BufferIndex < FMath::Min(ResultBufferCount, FirstBufferCount); ++BufferIndex)
				{
					// Expand component counts in vertex channels of the format mesh
					FMeshBuffer& result = Result->GetVertexBuffers().Buffers[BufferIndex];

					bool bResetOffsets = false;
					for (int32 c = 0; c < result.Channels.Num(); ++c)
					{
						int32 sb = -1;
						int32 sc = -1;
						pSecond->GetVertexBuffers().FindChannel
						(
							result.Channels[c].Semantic,
							result.Channels[c].SemanticIndex,
							&sb, &sc
						);

						if (sb >= 0)
						{
							const FMeshBuffer& second = pSecond->GetVertexBuffers().Buffers[sb];

							if (second.Channels[sc].ComponentCount>result.Channels[c].ComponentCount)
							{
								result.Channels[c].ComponentCount = second.Channels[sc].ComponentCount;
								bResetOffsets = true;
							}
						}
					}

					// Reset the channel offsets if necessary
					if (bResetOffsets)
					{
						Result->GetVertexBuffers().UpdateOffsets(BufferIndex);
					}
				}


				// Change the format of the bone indices buffer
				if (bChangeBoneIndicesFormat)
				{
					// Iterate all vertex buffers and update the format
					FMeshBufferSet& VertexBuffers = Result->GetVertexBuffers();
					for (int32 VertexBufferIndex = 0; VertexBufferIndex < VertexBuffers.Buffers.Num(); ++VertexBufferIndex)
					{
						FMeshBuffer& result = VertexBuffers.Buffers[VertexBufferIndex];

						const int32 ChannelsCount = VertexBuffers.GetBufferChannelCount(VertexBufferIndex);
						for (int32 ChannelIndex = 0; ChannelIndex < ChannelsCount; ++ChannelIndex)
						{
							if (result.Channels[ChannelIndex].Semantic == EMeshBufferSemantic::BoneIndices)
							{
								result.Channels[ChannelIndex].Format = BoneIndexFormat;

								// Reset offsets
								int32 offset = 0;
								for (int32 AuxChannelIndex = 0; AuxChannelIndex < ChannelsCount; ++AuxChannelIndex)
								{
									result.Channels[AuxChannelIndex].Offset = (uint8_t)offset;
									offset += result.Channels[AuxChannelIndex].ComponentCount
										*
										GetMeshFormatData(result.Channels[AuxChannelIndex].Format).SizeInBytes;
								}
								result.ElementSize = offset;
							}
						}
					}
				}

				// Manage vertex IDs
				if (bNeedsExplicitIds)
				{
					// Make sure the result format is suitable for the explicit IDs
					Result->MakeIdsExplicit();
				}
			}


			// Step 2: Fill the result buffers
			//-----------------------------------------------------------------------
			if (pFirst->VertexBuffers.IsDescriptor() || pSecond->VertexBuffers.IsDescriptor())
			{
				EnumAddFlags(Result->VertexBuffers.Flags, EMeshBufferSetFlags::IsDescriptor);
			}
			Result->VertexBuffers.SetElementCount(FirstVertexCount + SecondVertexCount);
			
			if (!Result->VertexBuffers.IsDescriptor())
			{
				MUTABLE_CPUPROFILER_SCOPE(ResultFill);
				
				// We have the final result vertex buffers structure: allocate the memory for them.
				int32 ResultBufferCount = Result->GetVertexBuffers().GetBufferCount();
				for (int32 ResultBufferIndex = 0; ResultBufferIndex < ResultBufferCount; ++ResultBufferIndex)
				{
					FMeshBuffer& ResultBuffer = Result->VertexBuffers.Buffers[ResultBufferIndex];

					// TODO: Don't assume the buffer order in First and Second matches Result, for more opportunities of fast-path
					bool bFirstFastPath = (ResultBufferIndex < FirstBufferCount)
						&&
						pFirst->VertexBuffers.HasSameFormat(ResultBufferIndex, Result->VertexBuffers, ResultBufferIndex);

					int32 FirstResultBufferSize = ResultBuffer.ElementSize * FirstVertexCount;
					uint8* Destination = ResultBuffer.Data.GetData();
					if (bFirstFastPath)
					{
						MUTABLE_CPUPROFILER_SCOPE(FirstFastPath);

						const FMeshBuffer& FirstBuffer = pFirst->VertexBuffers.Buffers[ResultBufferIndex];
						check(FirstResultBufferSize == FirstBuffer.Data.Num());
						FMemory::Memcpy(Destination, FirstBuffer.Data.GetData(), FirstResultBufferSize);
					}
					else
					{
						MUTABLE_CPUPROFILER_SCOPE(FirstSlowPath);

						int32 OffsetElements = 0;
						MeshFormatBuffer(pFirst->VertexBuffers, ResultBuffer, OffsetElements, true, pFirst->MeshIDPrefix);
					}


					bool bSecondFastPath = (ResultBufferIndex < SecondBufferCount)
						&&
						pSecond->VertexBuffers.HasSameFormat(ResultBufferIndex, Result->VertexBuffers, ResultBufferIndex);

					int32 SecondResultBufferSize = ResultBuffer.ElementSize * SecondVertexCount;
					Destination = ResultBuffer.Data.GetData() + FirstResultBufferSize;
					if (bSecondFastPath)
					{
						MUTABLE_CPUPROFILER_SCOPE(SecondFastPath);

						const FMeshBuffer& SecondBuffer = pSecond->VertexBuffers.Buffers[ResultBufferIndex];
						check(SecondResultBufferSize == SecondBuffer.Data.Num());
						FMemory::Memcpy(Destination, SecondBuffer.Data.GetData(), SecondResultBufferSize);
					}
					else
					{
						MUTABLE_CPUPROFILER_SCOPE(SecondSlowPath);

						int32 OffsetElements = FirstVertexCount;
						MeshFormatBuffer(pSecond->VertexBuffers, ResultBuffer, OffsetElements, true, pSecond->MeshIDPrefix);
					}
				}

				// TODO: This still needs to be optimized
				if (bRemapBoneIndices)
				{
					MUTABLE_CPUPROFILER_SCOPE(RemapBones);

					// We need to remap the bone indices of the second mesh vertices that we already copied to result
					check(!RemappedBoneMapIndices.IsEmpty());

					// Iterate all vertex buffers and update the format
					FMeshBufferSet& VertexBuffers = Result->GetVertexBuffers();
					for (int32 VertexBufferIndex = 0; VertexBufferIndex < VertexBuffers.Buffers.Num(); ++VertexBufferIndex)
					{
						FMeshBuffer& ResultBuffer = VertexBuffers.Buffers[VertexBufferIndex];

						const int32 ElemSize = VertexBuffers.GetElementSize(VertexBufferIndex);
						const int32 FirstSize = FirstVertexCount * ElemSize;

						const int32 ChannelsCount = VertexBuffers.GetBufferChannelCount(VertexBufferIndex);
						for (int32 ChannelIndex = 0; ChannelIndex < ChannelsCount; ++ChannelIndex)
						{
							if (ResultBuffer.Channels[ChannelIndex].Semantic != EMeshBufferSemantic::BoneIndices)
							{
								continue;
							}

							int32 ResultOffset = FirstSize + ResultBuffer.Channels[ChannelIndex].Offset;

							const int32 NumComponents = ResultBuffer.Channels[ChannelIndex].ComponentCount;

							// Bone indices may need remapping
							for (int32 VertexIndex = 0; VertexIndex < pSecond->GetVertexCount(); ++VertexIndex)
							{
								switch (BoneIndexFormat)
								{
								case EMeshBufferFormat::Int8:
								case EMeshBufferFormat::UInt8:
								{
									uint8* pD = reinterpret_cast<uint8*>(&ResultBuffer.Data[ResultOffset]);

									for (int32 ComponentIndex = 0; ComponentIndex < NumComponents; ++ComponentIndex)
									{
										uint8 BoneMapIndex = pD[ComponentIndex];

										// be defensive
										if (BoneMapIndex < NumBonesInSecondBoneMap)
										{
											pD[ComponentIndex] = (uint8)RemappedBoneMapIndices[BoneMapIndex];
										}
										else
										{
											pD[ComponentIndex] = 0;
										}
									}

									ResultOffset += ElemSize;
									break;
								}

								case EMeshBufferFormat::Int16:
								case EMeshBufferFormat::UInt16:
								{
									uint16* pD = reinterpret_cast<uint16*>(&ResultBuffer.Data[ResultOffset]);

									for (int32 ComponentIndex = 0; ComponentIndex < NumComponents; ++ComponentIndex)
									{
										uint16 BoneMapIndex = pD[ComponentIndex];

										// be defensive
										if (BoneMapIndex < NumBonesInSecondBoneMap)
										{
											pD[ComponentIndex] = (uint16)RemappedBoneMapIndices[BoneMapIndex];
										}
										else
										{
											pD[ComponentIndex] = 0;
										}
									}

									ResultOffset += ElemSize;
									break;
								}

								case EMeshBufferFormat::Int32:
								case EMeshBufferFormat::UInt32:
								{
									// Unreal does not support 32 bit bone indices
									checkf(false, TEXT("Format not supported."));
									break;
								}

								default:
									checkf(false, TEXT("Format not supported."));
								}
							}
						}
					}
				}
			}
		}


		// SkinWeightProfiles
		//-----------------
		SkeletalMeshConversionUtils::MeshMergeSkinWeightProfiles(*Result, { pFirst, pSecond });

		// The bone indices of the profiles index the BoneMap, like the ones of the vertices.
		if (bRemapBoneIndices && !Result->SkinWeightProfiles.IsEmpty())
		{
			RemapMergedSkinWeightProfilesBoneIndices(*Result, *pFirst, RemappedBoneMapIndices, MaxNumBonesInBoneMaps > MAX_uint8);
		}

		// Streamed Resources
		Result->AssetUserDataIds = pFirst->AssetUserDataIds;
		Result->AssetUserData = pFirst->AssetUserData;

		for (PASSTHROUGH_ID AssetUserDataId : pSecond->AssetUserDataIds)
		{
			Result->AssetUserDataIds.AddUnique(AssetUserDataId);
		}

		const int32 NumAsserUserData = pSecond->AssetUserData.Num();
		for (int32 Index = 0; Index < NumAsserUserData; ++Index)
		{
			Result->AssetUserData.AddUnique(pSecond->AssetUserData[Index]);
		}
	
		// Mesh morphs
		constexpr EMorphUsageFlags MorphUsageFilter = EMorphUsageFlags::Merged;
		if (pFirst->HasMorphs() && !pSecond->HasMorphs())
		{
			Result->Morph = pFirst->Morph;
			Result->MorphDataBuffer = pFirst->MorphDataBuffer;
			OpMeshMergeMorphsInternal::FixMorphIndicesSurfaceMetadataAndApplyFilter(*Result, 0, 0, MorphUsageFilter);
		}
		else if (!pFirst->HasMorphs() && pSecond->HasMorphs())
		{
			Result->Morph = pSecond->Morph;
			Result->MorphDataBuffer = pSecond->MorphDataBuffer;

			int32 SurfaceOffset = bMergeSurfaces ? 0 : pFirst->Surfaces.Num();
			OpMeshMergeMorphsInternal::FixMorphIndicesSurfaceMetadataAndApplyFilter(*Result, pFirst->GetVertexCount(), SurfaceOffset, MorphUsageFilter);
		}
		else if (pFirst->HasMorphs() && pSecond->HasMorphs())
		{
			OpMeshMergeMorphsInternal::MergeMorphs(*Result, *pFirst, *pSecond, bMergeSurfaces, MorphUsageFilter);
		}

		// Cloth
		if (bMergeSurfaces)
		{
			if (pFirst->ClothSections[0].IsValid() && !pSecond->ClothSections[0].IsValid())
			{
				OpMeshMergeClothInternal::CopyClothFirst(*Result, *pFirst, *pSecond);	
			}
			else if (!pFirst->ClothSections[0].IsValid() && pSecond->ClothSections[0].IsValid())
			{
				OpMeshMergeClothInternal::CopyClothSecond(*Result, *pFirst, *pSecond);
			}
			else if (pFirst->ClothSections[0].IsValid() && pSecond->ClothSections[0].IsValid())
			{
				UE_LOGF(LogMutableCore, Error, "Merging two mesh sections with cloth is not supported.");
				OpMeshMergeClothInternal::CopyClothFirst(*Result, *pFirst, *pSecond);
			}
		}
		else
		{
			for (int32 SectionIndexFirst = 0; SectionIndexFirst < pFirst->ClothSections.Num(); ++SectionIndexFirst)
			{
				Result->ClothSections[SectionIndexFirst] = pFirst->ClothSections[SectionIndexFirst];
			}

			for (int32 SectionIndexSecond = 0; SectionIndexSecond < pSecond->ClothSections.Num(); ++SectionIndexSecond)
			{
				Result->ClothSections[pFirst->Surfaces.Num() + SectionIndexSecond] = pSecond->ClothSections[SectionIndexSecond];
			}
		}
	}
}
