// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuCO/UnrealConversionUtils.h"

#include "MuCO/CustomizableObject.h"
#include "IO/IoStatus.h"
#include "MuCO/CustomizableObjectPrivate.h"
#include "MuCO/CustomizableObjectSystemPrivate.h"
#include "MuCO/UnrealToMutableTextureConversionUtils.h"
#include "MuR/AnimClass.h"
#include "MuR/Skeleton.h"
#include "MuR/Mesh.h"
#include "MuR/SkeletalMesh.h"
#include "MuR/LOD.h"
#include "MuR/Material.h"
#include "MuR/MeshBufferSet.h"
#include "MuR/MeshBufferUtils.h"
#include "MuR/MutableTrace.h"
#include "MuR/SkeletalMeshConversionUtils.h"
#include "Animation/Skeleton.h"
#include "Containers/StaticArray.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/TextureStreamingTypes.h"
#include "UObject/StrongObjectPtr.h"
#include "GPUSkinVertexFactory.h"
#include "SkinnedAssetCompiler.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/MorphTargetVertexCodec.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"


class USkeleton;

namespace UnrealConversionUtils
{
	/**
	 * Compute the minimum and maximum values for the morphs models.
	 *
	 * @param MorphTargets     Morph target form which to compute the minimum an maximum values.
	 * @param OutMinimumValues Per morph minimum values result. Must have the same size as MorphTargets.
	 * @param OutMaximumValues Per morph maximum values result. Must have the same size as MorphTargets.
	 */
	void ComputeMorphTargetsMinAndMaxValues(TConstArrayView<const FMorphTargetLODModel*> MorphTargets, TArrayView<FVector4f> OutMinimumValues, TArrayView<FVector4f> OutMaximumValues)
	{
		check(OutMinimumValues.Num() == MorphTargets.Num());
		check(OutMaximumValues.Num() == MorphTargets.Num());

		for (int32 MorphIndex = 0; MorphIndex < MorphTargets.Num(); ++MorphIndex)
		{
			const FMorphTargetLODModel* MorphLODModel = MorphTargets[MorphIndex];

			FVector4f MaximumValues = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
			FVector4f MinimumValues = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);

			if (MorphLODModel && MorphLODModel->Vertices.Num())
			{
				MaximumValues = FVector4f(-FLT_MAX, -FLT_MAX, -FLT_MAX, -FLT_MAX);
				MinimumValues = FVector4f(FLT_MAX, FLT_MAX, FLT_MAX, FLT_MAX);

				for (const FMorphTargetDelta& MorphDelta : MorphLODModel->Vertices)
				{
					const FVector3f& PositionDelta = MorphDelta.PositionDelta;
					const FVector3f& TangentZDelta = MorphDelta.TangentZDelta;

					MaximumValues[0] = FMath::Max(MaximumValues[0], PositionDelta.X);
					MaximumValues[1] = FMath::Max(MaximumValues[1], PositionDelta.Y);
					MaximumValues[2] = FMath::Max(MaximumValues[2], PositionDelta.Z);
					MaximumValues[3] = FMath::Max(MaximumValues[3], FMath::Max(TangentZDelta.X, FMath::Max(TangentZDelta.Y, TangentZDelta.Z)));

					MinimumValues[0] = FMath::Min(MinimumValues[0], PositionDelta.X);
					MinimumValues[1] = FMath::Min(MinimumValues[1], PositionDelta.Y);
					MinimumValues[2] = FMath::Min(MinimumValues[2], PositionDelta.Z);
					MinimumValues[3] = FMath::Min(MinimumValues[3], FMath::Min(TangentZDelta.X, FMath::Min(TangentZDelta.Y, TangentZDelta.Z)));

				}
			}

			OutMinimumValues[MorphIndex] = MinimumValues;
			OutMaximumValues[MorphIndex] = MaximumValues;
		}
	}

	void SetMorphData(
			TNotNull<UE::Mutable::Private::FMesh*> Result, 
			TNotNull<const USkeletalMesh*> SkeletalMesh, 
			int32 LODIndex, int32 SectionIndex, 
			uint32 SourceSectionBaseVertexIndex, uint32 SourceSectionNumVertices, uint32 SourceMeshNumVertices, 
			FMorphTargetVertexInfoBuffers* OptionalMorphTargetVertexBuffer,
			bool bHasMeshData)
	{
		using namespace UE::MorphTargetVertexCodec;
		const FSkeletalMeshLODInfo* SkeletalMeshLODInfo = SkeletalMesh->GetLODInfo(LODIndex);

		const TArray<TObjectPtr<UMorphTarget>>& MorphTargets = SkeletalMesh->GetMorphTargets();
		for (UMorphTarget* MorphTarget : MorphTargets)
		{
			if (!MorphTarget)
			{
				continue;
			}
			
			TArray<FMorphTargetLODModel>& MorphLODModels = MorphTarget->GetMorphLODModels();

			if (MorphLODModels.IsValidIndex(LODIndex) && MorphLODModels[LODIndex].SectionIndices.Contains(SectionIndex))
			{
				Result->Morph.Names.Add(MorphTarget->GetFName());
				Result->Morph.UsageFlagsPerMorph.Add(UE::Mutable::Private::EMorphUsageFlags::None);
			
				// Init with one surface. 
				Result->Morph.SurfacesInUsePerMorph.Emplace_GetRef().Init(0, 1);
			}
		}

		TArray<uint32> RuntimeCompressedMorphData;
#if !WITH_EDITOR
		if (!OptionalMorphTargetVertexBuffer && bHasMeshData && !FMorphTargetVertexInfoBuffers::IsPlatformShaderSupported(GMaxRHIShaderPlatform))
		{
			MUTABLE_CPUPROFILER_SCOPE(GatherCompressedMorphs)

			// On cooked platforms without GPU morph targets support, FMorphTargetLODModel vertices are stripped and the morph
			// data is only located in FMorphTargetCompressedLODModel. Pack it with the same layout as FMorphTargetVertexInfoBuffers.
			TArray<const FMorphTargetCompressedLODModel*> CompressedMorphTargetLODs;
			CompressedMorphTargetLODs.Reserve(MorphTargets.Num());

			for (const UMorphTarget* MorphTarget : MorphTargets)
			{
				if (!MorphTarget)
				{
					continue;
				}

				const TArray<FMorphTargetLODModel>& MorphLODModels = MorphTarget->GetMorphLODModels();
				if (MorphLODModels.IsValidIndex(LODIndex) && MorphLODModels[LODIndex].SectionIndices.Contains(SectionIndex))
				{
					const TArray<FMorphTargetCompressedLODModel>& CompressedLODModels = MorphTarget->GetCompressedLODModels();
					const bool bHasCompressedData = CompressedLODModels.IsValidIndex(LODIndex) && !CompressedLODModels[LODIndex].PackedDeltaHeaders.IsEmpty();

					CompressedMorphTargetLODs.Add(bHasCompressedData ? &CompressedLODModels[LODIndex] : nullptr);
				}
			}

			check(CompressedMorphTargetLODs.Num() == Result->Morph.Names.Num());

			Result->Morph.BatchStartOffsetPerMorph.Empty(CompressedMorphTargetLODs.Num());
			Result->Morph.BatchesPerMorph.Empty(CompressedMorphTargetLODs.Num());
			Result->Morph.MaximumValuePerMorph.Empty(CompressedMorphTargetLODs.Num());
			Result->Morph.MinimumValuePerMorph.Empty(CompressedMorphTargetLODs.Num());

			// All morphs are expected to have the same precision. Use the default ones if there is no data.
			float PositionPrecision = ComputePositionPrecision(SkeletalMeshLODInfo->MorphTargetPositionErrorTolerance);
			float TangentZPrecision = ComputeTangentPrecision();
			bool bPrecisionFound = false;

			uint32 NumTotalBatches = 0;
			int32 TotalDataSizeInDwords = 0;
			for (const FMorphTargetCompressedLODModel* CompressedModel : CompressedMorphTargetLODs)
			{
				if (!CompressedModel)
				{
					continue;
				}

				if (!bPrecisionFound)
				{
					PositionPrecision = CompressedModel->PositionPrecision;
					TangentZPrecision = CompressedModel->TangentPrecision;
					bPrecisionFound = true;
				}
				else
				{
					ensure(PositionPrecision == CompressedModel->PositionPrecision && TangentZPrecision == CompressedModel->TangentPrecision);
				}

				NumTotalBatches += CompressedModel->PackedDeltaHeaders.Num();
				TotalDataSizeInDwords += CompressedModel->PackedDeltaHeaders.Num() * NumBatchHeaderDwords + CompressedModel->PackedDeltaData.Num();
			}

			RuntimeCompressedMorphData.Reserve(TotalDataSizeInDwords);

			// Write headers packed with data offsets relative to the beginning of the buffer. Compute min and max values.
			uint32 DataOffsetFixupInBytes = NumTotalBatches * NumBatchHeaderDwords * sizeof(uint32);
			uint32 BatchStartOffset = 0;

			// Min and max values are computed only from the deltas in the section. Values from different sections
			// affected by the same morph are combined when the meshes are merged.
			const uint32 SectionRangeBegin = SourceSectionBaseVertexIndex;
			const uint32 SectionRangeEnd = SourceSectionBaseVertexIndex + SourceSectionNumVertices;

			TArray<FQuantizedDelta, TInlineAllocator<BatchSize>> QuantizedDeltas;
			for (const FMorphTargetCompressedLODModel* CompressedModel : CompressedMorphTargetLODs)
			{
				uint32 MorphNumBatches = 0;
				FVector4f MaximumValues = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);
				FVector4f MinimumValues = FVector4f(0.0f, 0.0f, 0.0f, 0.0f);

				if (CompressedModel)
				{
					MorphNumBatches = CompressedModel->PackedDeltaHeaders.Num();

					FVector4f MorphMaximumValues = FVector4f(-FLT_MAX, -FLT_MAX, -FLT_MAX, -FLT_MAX);
					FVector4f MorphMinimumValues = FVector4f(FLT_MAX, FLT_MAX, FLT_MAX, FLT_MAX);
					bool bHasDeltas = false;

					const int32 NumBatches = CompressedModel->PackedDeltaHeaders.Num();
					for (int32 BatchIndex = 0; BatchIndex < NumBatches; ++BatchIndex)
					{
						const FDeltaBatchHeader& BatchHeader = CompressedModel->PackedDeltaHeaders[BatchIndex];

						FDeltaBatchHeader PackedBatchHeader = BatchHeader;
						PackedBatchHeader.DataOffset += DataOffsetFixupInBytes;

						TStaticArray<uint32, NumBatchHeaderDwords> HeaderData;
						WriteHeader(PackedBatchHeader, HeaderData);
						RuntimeCompressedMorphData.Append(HeaderData);

						if (BatchHeader.NumElements == 0)
						{
							continue;
						}

						// Batches are sorted by vertex index and IndexMin is the lowest index in the batch. Only dequantize
						// the batches that could have deltas in the section range. Same criteria as the section extraction below.
						const bool bIsBatchAfterSection = BatchHeader.IndexMin >= SectionRangeEnd;
						const bool bIsBatchBeforeSection = BatchIndex + 1 < NumBatches &&
								CompressedModel->PackedDeltaHeaders[BatchIndex + 1].IndexMin < SectionRangeBegin;

						if (bIsBatchAfterSection || bIsBatchBeforeSection)
						{
							continue;
						}

						const uint32 BatchDataOffsetInDwords = BatchHeader.DataOffset / sizeof(uint32);
						const uint32 BatchNumDwords = CalculateBatchDwords(BatchHeader);
						check(BatchDataOffsetInDwords + BatchNumDwords <= (uint32)CompressedModel->PackedDeltaData.Num());

						QuantizedDeltas.SetNumUninitialized(BatchHeader.NumElements, EAllowShrinking::No);
						ReadQuantizedDeltas(
								QuantizedDeltas, BatchHeader,
								TConstArrayView<uint32>(CompressedModel->PackedDeltaData.GetData() + BatchDataOffsetInDwords, BatchNumDwords));

						for (const FQuantizedDelta& QuantizedDelta : QuantizedDeltas)
						{
							if (QuantizedDelta.Index < SectionRangeBegin || QuantizedDelta.Index >= SectionRangeEnd)
							{
								continue;
							}

							FMorphTargetDelta Delta;
							DequantizeDelta(Delta, BatchHeader.bTangents, QuantizedDelta, CompressedModel->PositionPrecision, CompressedModel->TangentPrecision);

							const FVector3f& PositionDelta = Delta.PositionDelta;
							const FVector3f& TangentZDelta = Delta.TangentZDelta;

							MorphMaximumValues[0] = FMath::Max(MorphMaximumValues[0], PositionDelta.X);
							MorphMaximumValues[1] = FMath::Max(MorphMaximumValues[1], PositionDelta.Y);
							MorphMaximumValues[2] = FMath::Max(MorphMaximumValues[2], PositionDelta.Z);
							MorphMaximumValues[3] = FMath::Max(MorphMaximumValues[3], FMath::Max(TangentZDelta.X, FMath::Max(TangentZDelta.Y, TangentZDelta.Z)));

							MorphMinimumValues[0] = FMath::Min(MorphMinimumValues[0], PositionDelta.X);
							MorphMinimumValues[1] = FMath::Min(MorphMinimumValues[1], PositionDelta.Y);
							MorphMinimumValues[2] = FMath::Min(MorphMinimumValues[2], PositionDelta.Z);
							MorphMinimumValues[3] = FMath::Min(MorphMinimumValues[3], FMath::Min(TangentZDelta.X, FMath::Min(TangentZDelta.Y, TangentZDelta.Z)));

							bHasDeltas = true;
						}
					}

					if (bHasDeltas)
					{
						MaximumValues = MorphMaximumValues;
						MinimumValues = MorphMinimumValues;
					}

					DataOffsetFixupInBytes += CompressedModel->PackedDeltaData.NumBytes();
				}

				Result->Morph.BatchStartOffsetPerMorph.Add(BatchStartOffset);
				Result->Morph.BatchesPerMorph.Add(MorphNumBatches);
				Result->Morph.MaximumValuePerMorph.Add(MaximumValues);
				Result->Morph.MinimumValuePerMorph.Add(MinimumValues);

				BatchStartOffset += MorphNumBatches;
			}

			check(BatchStartOffset == NumTotalBatches);

			// Append deltas data after all the headers.
			for (const FMorphTargetCompressedLODModel* CompressedModel : CompressedMorphTargetLODs)
			{
				if (CompressedModel)
				{
					RuntimeCompressedMorphData.Append(CompressedModel->PackedDeltaData);
				}
			}

			check(TotalDataSizeInDwords == RuntimeCompressedMorphData.Num());

			Result->Morph.PositionPrecision = PositionPrecision;
			Result->Morph.TangentZPrecision = TangentZPrecision;
			Result->Morph.NumTotalBatches = NumTotalBatches;
		}
		else
#endif
		if (!OptionalMorphTargetVertexBuffer)
		{
			MUTABLE_CPUPROFILER_SCOPE(CompressMorphs)

			// In Editor morph data is not compressed and is located in FMorphTargetLODModel.	
			TArray<const FMorphTargetLODModel*> MorphTargetLODs;
			MorphTargetLODs.Reserve(MorphTargets.Num());

			for (UMorphTarget* MorphTarget : MorphTargets)
			{
				if (!MorphTarget)
				{
					continue;
				}

				TArray<FMorphTargetLODModel>& MorphLODModels = MorphTarget->GetMorphLODModels();
				if (MorphLODModels.IsValidIndex(LODIndex) && MorphLODModels[LODIndex].SectionIndices.Contains(SectionIndex))
				{
					MorphTargetLODs.Add(&MorphLODModels[LODIndex]);
				}
			}

			check(MorphTargetLODs.Num() == Result->Morph.Names.Num());
			
			Result->Morph.BatchStartOffsetPerMorph.Empty(MorphTargetLODs.Num());
			Result->Morph.BatchesPerMorph.Empty(MorphTargetLODs.Num());
			Result->Morph.MaximumValuePerMorph.Empty(MorphTargetLODs.Num());
			Result->Morph.MinimumValuePerMorph.Empty(MorphTargetLODs.Num());

			// NOTE: Here we are compressing the morphs for all sections. This could be avoided pre-filtering
			// the morph vertices in the section. This is done this way so the post-compress filtering is applied
			// in editor to mimic what will happen with cooked data.	
			
			const float PositionPrecision = ComputePositionPrecision(SkeletalMeshLODInfo->MorphTargetPositionErrorTolerance);
			const float TangentZPrecision = ComputeTangentPrecision();

			TArray<FDeltaBatchHeader> BatchHeaders;
			TArray<uint32> BitstreamData;
		
			for (const FMorphTargetLODModel* MorphModel : MorphTargetLODs)
			{
				if (!MorphModel)
				{
					continue;
				}
				
				uint32 BatchStartOffset = BatchHeaders.Num();
				
				FVector4f MinimumValues;
				FVector4f MaximumValues;

				ComputeMorphTargetsMinAndMaxValues(
						TConstArrayView<const FMorphTargetLODModel*>(&MorphModel, 1),
						TArrayView<FVector4f>(&MinimumValues, 1),
						TArrayView<FVector4f>(&MaximumValues, 1));

				// Encode the actual morph vertex info into the quantized bitstream. NeedsTangents set to null 
				// as we always need tangents.
				Encode(MorphModel->Vertices, nullptr, PositionPrecision, TangentZPrecision, BatchHeaders, BitstreamData);
			
				const uint32 MorphNumBatches = BatchHeaders.Num() - BatchStartOffset;
				Result->Morph.BatchStartOffsetPerMorph.Add(BatchStartOffset);
				Result->Morph.BatchesPerMorph.Add(MorphNumBatches);
				Result->Morph.MaximumValuePerMorph.Add(MaximumValues);
				Result->Morph.MinimumValuePerMorph.Add(MinimumValues);
			}
		
			Result->Morph.PositionPrecision = PositionPrecision;
			Result->Morph.TangentZPrecision = TangentZPrecision;
			Result->Morph.NumTotalBatches = BatchHeaders.Num();
			
			// Fix batch headers and write them packed.
			for (FDeltaBatchHeader& BatchHeader : BatchHeaders)
			{
				BatchHeader.DataOffset += BatchHeaders.Num() * NumBatchHeaderDwords*sizeof(uint32);

				TStaticArray<uint32, NumBatchHeaderDwords> HeaderData;
				WriteHeader(BatchHeader, HeaderData);
				RuntimeCompressedMorphData.Append(HeaderData);
			}

			RuntimeCompressedMorphData.Append(BitstreamData);
		}

		const TConstArrayView<uint32> SourceMorphDataView = !OptionalMorphTargetVertexBuffer 
				? TConstArrayView<uint32>(RuntimeCompressedMorphData)
				: TConstArrayView<uint32>(OptionalMorphTargetVertexBuffer->GetData(), OptionalMorphTargetVertexBuffer->GetMorphDataSizeInBytes()/sizeof(uint32));

		if (SourceMorphDataView.GetData())
		{	
			MUTABLE_CPUPROFILER_SCOPE(ExtractSectionMorphs)
			UE::Mutable::Private::FMeshMorph& Morph = Result->Morph;
		
			if (OptionalMorphTargetVertexBuffer)
			{
				check(OptionalMorphTargetVertexBuffer->IsMorphCPUDataValid());

				const int32 NumMorphs = OptionalMorphTargetVertexBuffer->GetNumMorphs();
				Morph.MaximumValuePerMorph.SetNumUninitialized(NumMorphs);
				Morph.MinimumValuePerMorph.SetNumUninitialized(NumMorphs);
				Morph.BatchStartOffsetPerMorph.SetNumUninitialized(NumMorphs);
				Morph.BatchesPerMorph.SetNumUninitialized(NumMorphs);

				for (int32 MorphIndex = 0; MorphIndex < NumMorphs; ++MorphIndex)
				{
					Morph.MaximumValuePerMorph[MorphIndex] = OptionalMorphTargetVertexBuffer->GetMaximumMorphScale(MorphIndex);
					Morph.MinimumValuePerMorph[MorphIndex] = OptionalMorphTargetVertexBuffer->GetMinimumMorphScale(MorphIndex);
					Morph.BatchStartOffsetPerMorph[MorphIndex] = OptionalMorphTargetVertexBuffer->GetBatchStartOffset(MorphIndex);
					Morph.BatchesPerMorph[MorphIndex] = OptionalMorphTargetVertexBuffer->GetNumBatches(MorphIndex);
					Morph.NumTotalBatches = OptionalMorphTargetVertexBuffer->GetNumBatches();
					Morph.PositionPrecision = OptionalMorphTargetVertexBuffer->GetPositionPrecision();
					Morph.TangentZPrecision = OptionalMorphTargetVertexBuffer->GetTangentZPrecision();
				}
			}

			// Strip all vertices not in this section.
			const int32 SectionVertexRangeBegin = SourceSectionBaseVertexIndex;
			const int32 SectionVertexRangeEnd   = SourceSectionBaseVertexIndex + SourceSectionNumVertices;

			uint32 TotalNumBatches = 0;
			uint32 CumulativeDataOffsetInDwords = 0;

			int32 NumMorphs = Morph.BatchStartOffsetPerMorph.Num();
			for (int32 MorphIndex = 0; MorphIndex < NumMorphs; ++MorphIndex)
			{	
				const int32 SourceMorphNumBatches = Morph.BatchesPerMorph[MorphIndex];
				const int32 SourceBatchOffset = Morph.BatchStartOffsetPerMorph[MorphIndex]; 

				if (SourceMorphNumBatches == 0)
				{
					continue;
				}

				int32 BatchIndex = 0;
				for ( ; BatchIndex < SourceMorphNumBatches; ++BatchIndex)
				{
					FDeltaBatchHeader BatchHeader;
					TConstArrayView<uint32> BatchHeaderDataView(
							SourceMorphDataView.GetData() + (SourceBatchOffset + BatchIndex) * NumBatchHeaderDwords, 
							NumBatchHeaderDwords); 

					ReadHeader(BatchHeader, BatchHeaderDataView);

					if (BatchHeader.IndexMin >= (uint32)SectionVertexRangeBegin)
					{
						break;
					}
				}

				// The previous batch could have deltas in the section range.
				int32 FirstSectionBatchIndex = FMath::Max(0, BatchIndex - 1);

				for ( ; BatchIndex < SourceMorphNumBatches; ++BatchIndex)
				{
					FDeltaBatchHeader BatchHeader;
					TConstArrayView<uint32> BatchHeaderDataView(
							SourceMorphDataView.GetData() + (SourceBatchOffset + BatchIndex) * NumBatchHeaderDwords, 
							NumBatchHeaderDwords); 

					ReadHeader(BatchHeader, BatchHeaderDataView);

					if (BatchHeader.IndexMin >= (uint32)SectionVertexRangeEnd)
					{
						break;
					}
				}
				
				int32 LastSectionBatchIndex = FMath::Max(0, BatchIndex - 1);

				uint32 NumSectionMorphBatches = LastSectionBatchIndex + 1 - FirstSectionBatchIndex;
				
				TConstArrayView<uint32> SectionMorphHeadersView(
							SourceMorphDataView.GetData() + (SourceBatchOffset + FirstSectionBatchIndex) * NumBatchHeaderDwords, 
							NumSectionMorphBatches * NumBatchHeaderDwords);

				Result->MorphDataBuffer.Append(SectionMorphHeadersView);

				Result->Morph.BatchStartOffsetPerMorph[MorphIndex] = CumulativeDataOffsetInDwords / NumBatchHeaderDwords;
				Result->Morph.BatchesPerMorph[MorphIndex] = NumSectionMorphBatches;
				TotalNumBatches += NumSectionMorphBatches;
				CumulativeDataOffsetInDwords += SectionMorphHeadersView.Num();
			}
			
			Result->Morph.NumTotalBatches = TotalNumBatches;

			auto TrimBatchDeltasNotInRange = [](
					int32 VertexRangeBegin, int32 VertexRangeEnd,
					FDeltaBatchHeader& InOutBatchHeader,
					TConstArrayView<uint32> DeltasData,
					TArrayView<uint32> OutBatchDeltasData)
			{
				TConstArrayView<uint32> BatchDeltasData(
						DeltasData.GetData() + (InOutBatchHeader.DataOffset / sizeof(uint32)), 
						CalculateBatchDwords(InOutBatchHeader));
			
				TArray<FQuantizedDelta, TInlineAllocator<UE::MorphTargetVertexCodec::BatchSize>> QuantizedDeltas;
				QuantizedDeltas.SetNumUninitialized(UE::MorphTargetVertexCodec::BatchSize);

				ReadQuantizedDeltas(QuantizedDeltas, InOutBatchHeader, BatchDeltasData);

				int32 NewIndexMin = InOutBatchHeader.IndexMin;
				uint32 DeltaIndex = 0;
				for ( ; DeltaIndex < InOutBatchHeader.NumElements; ++DeltaIndex)
				{
					int32 DeltaVertexIdx = QuantizedDeltas[DeltaIndex].Index;

					if (DeltaVertexIdx >= VertexRangeBegin)
					{
						NewIndexMin = DeltaVertexIdx;
						break;
					}
				}

				int32 DeltaIndexBegin = DeltaIndex;

				for ( ; DeltaIndex < InOutBatchHeader.NumElements; ++DeltaIndex)
				{
					int32 DeltaVertexIdx = QuantizedDeltas[DeltaIndex].Index;
					
					if (DeltaVertexIdx >= VertexRangeEnd)
					{
						break;
					}
				}

				InOutBatchHeader.IndexMin    = NewIndexMin;
				InOutBatchHeader.NumElements = DeltaIndex - DeltaIndexBegin;

				check(InOutBatchHeader.NumElements * sizeof(FQuantizedDelta) <= QuantizedDeltas.NumBytes());
				FMemory::Memmove(
						QuantizedDeltas.GetData(), 
						QuantizedDeltas.GetData() + DeltaIndexBegin,
						InOutBatchHeader.NumElements * sizeof(FQuantizedDelta));
				
				WriteQuantizedDeltas(QuantizedDeltas, InOutBatchHeader, OutBatchDeltasData);
			};

			for (int32 MorphIndex = 0; MorphIndex < NumMorphs; ++MorphIndex)
			{
				const int32 MorphNumBatches = Result->Morph.BatchesPerMorph[MorphIndex];
				const int32 BatchOffset = Result->Morph.BatchStartOffsetPerMorph[MorphIndex]; 
		
				if (MorphNumBatches == 0)
				{
					continue;
				}

				TArrayView<uint32> MorphBatchHeadersView(
						Result->MorphDataBuffer.GetData() + BatchOffset * NumBatchHeaderDwords,
						MorphNumBatches * NumBatchHeaderDwords);

				// Batches still point to the source data.
				FDeltaBatchHeader FirstBatchHeader;
				TArrayView<uint32> FirstBatchHeaderDataView(
						MorphBatchHeadersView.GetData(), NumBatchHeaderDwords);
				ReadHeader(FirstBatchHeader, FirstBatchHeaderDataView);

				FDeltaBatchHeader LastBatchHeader;
				TArrayView<uint32> LastBatchHeaderDataView(
						MorphBatchHeadersView.GetData() + (MorphNumBatches - 1)*NumBatchHeaderDwords, NumBatchHeaderDwords);
				ReadHeader(LastBatchHeader, LastBatchHeaderDataView);

				FDeltaBatchHeader FirstFullBatchHeader;
				FDeltaBatchHeader LastFullBatchHeader;
				
				TConstArrayView<uint32> SourceFullBatchesDataView;
				if (MorphNumBatches > 2)
				{
					TArrayView<uint32> FirstFullBatchHeaderDataView(
							MorphBatchHeadersView.GetData() + 1*NumBatchHeaderDwords, NumBatchHeaderDwords);
					ReadHeader(FirstFullBatchHeader, FirstFullBatchHeaderDataView);

					TArrayView<uint32> LastFullBatchHeaderDataView(
							MorphBatchHeadersView.GetData() + (MorphNumBatches - 2)*NumBatchHeaderDwords, NumBatchHeaderDwords);
					ReadHeader(LastFullBatchHeader, LastFullBatchHeaderDataView);

					SourceFullBatchesDataView = TConstArrayView<uint32>(
						SourceMorphDataView.GetData() + (FirstFullBatchHeader.DataOffset / sizeof(uint32)),
						((LastFullBatchHeader.DataOffset - FirstFullBatchHeader.DataOffset) / sizeof(uint32)) + CalculateBatchDwords(LastFullBatchHeader));
				}

				TArray<uint32, TInlineAllocator<BatchSize*sizeof(FQuantizedDelta)/sizeof(uint32)>> PartialBatchDeltaStorage;
				uint32 PartialBatchDeltaStorageDwords = FMath::Max(CalculateBatchDwords(FirstBatchHeader), CalculateBatchDwords(LastBatchHeader));
				PartialBatchDeltaStorage.SetNumUninitialized(PartialBatchDeltaStorageDwords);

				// We are potentially reallocating, views will be invalidated after the reserve or any append.
				// TODO: We can know an accurate upper-bound of the final size beforehand only looking at source 
				// headers, pre-compute the size and only make one allocation.
				Result->MorphDataBuffer.Reserve(
						MorphBatchHeadersView.Num() + SourceFullBatchesDataView.Num() + 
						CalculateBatchDwords(FirstBatchHeader) + CalculateBatchDwords(LastBatchHeader));

				TrimBatchDeltasNotInRange(
						SectionVertexRangeBegin, SectionVertexRangeEnd, FirstBatchHeader, SourceMorphDataView, PartialBatchDeltaStorage);
				
				FirstBatchHeaderDataView = TArrayView<uint32>(
						Result->MorphDataBuffer.GetData() + BatchOffset*NumBatchHeaderDwords, NumBatchHeaderDwords);
				WriteHeader(FirstBatchHeader, FirstBatchHeaderDataView);			

				// Batch size may have changed, CalculateBatchDwords value cannot be cached from previous query. 
				Result->MorphDataBuffer.Append(
						TArrayView<uint32>(PartialBatchDeltaStorage.GetData(), CalculateBatchDwords(FirstBatchHeader)));
			
				// SourceFullBatchesDataView is expected to be empty in some cases.
				Result->MorphDataBuffer.Append(SourceFullBatchesDataView);

				if (MorphNumBatches > 1)
				{
					PartialBatchDeltaStorage.SetNumUninitialized(CalculateBatchDwords(LastBatchHeader), EAllowShrinking::No);

					TrimBatchDeltasNotInRange(
							SectionVertexRangeBegin, SectionVertexRangeEnd, LastBatchHeader, SourceMorphDataView, PartialBatchDeltaStorage);
					
					LastBatchHeaderDataView = TArrayView<uint32>(
							Result->MorphDataBuffer.GetData() + (BatchOffset + MorphNumBatches - 1)*NumBatchHeaderDwords, NumBatchHeaderDwords);
					WriteHeader(LastBatchHeader, LastBatchHeaderDataView);					

					// Batch size may have changed, CalculateBatchDwords value cannot be cached from previous query. 
					Result->MorphDataBuffer.Append(
							TArrayView<uint32>(PartialBatchDeltaStorage.GetData(), CalculateBatchDwords(LastBatchHeader)));
				}

				int32 NumMorphBatches = Result->Morph.BatchesPerMorph[MorphIndex]; 

				// Batch header fixup.
				TArrayView<uint32> BatchHeadersData(
						Result->MorphDataBuffer.GetData() + Result->Morph.BatchStartOffsetPerMorph[MorphIndex] * NumBatchHeaderDwords, 
						NumMorphBatches * NumBatchHeaderDwords);
				
				for (int32 BatchIndex = 0; BatchIndex < NumMorphBatches; ++BatchIndex)
				{
					TArrayView<uint32> BatchHeaderData(
							BatchHeadersData.GetData() + BatchIndex*NumBatchHeaderDwords, NumBatchHeaderDwords);

					FDeltaBatchHeader BatchHeader;
					ReadHeader(BatchHeader, BatchHeaderData);

					if (BatchHeader.NumElements != 0)
					{
						check(BatchHeader.IndexMin >= (uint32)SectionVertexRangeBegin);
						BatchHeader.IndexMin = BatchHeader.IndexMin - SectionVertexRangeBegin;
						BatchHeader.DataOffset = CumulativeDataOffsetInDwords * sizeof(uint32);
						CumulativeDataOffsetInDwords += CalculateBatchDwords(BatchHeader);
					}
					else
					{
						BatchHeader.IndexMin   = 0;
						BatchHeader.DataOffset = CumulativeDataOffsetInDwords * sizeof(uint32);
					}

					WriteHeader(BatchHeader, BatchHeaderData);
				}
			}
		}
	}

	struct FMeshConversionContext
	{
		TStrongObjectPtr<USkeletalMesh> SkeletalMesh;
		int32 LODIndex = 0;

		FSkeletalMeshLODRenderData StreamedLOD { /* AddRef= */ false };
		FSkeletalMeshLODRenderData* OriginalLOD = nullptr;
		FSkeletalMeshLODRenderData* DataLOD = nullptr;
		TUniquePtr<IBulkDataIORequest> Request;
		bool bLoadError = false;
	};

	/**
	 * Convert the SkinWeightProfiles of the SkeletalMesh that override vertices of the given section.
	 * Bone indices are in the same space as the section skin buffer, so no remap is needed.
	 * Without DataLOD (descriptor) only the metadata is filled.
	 */
	void ConvertSkinWeightProfiles(const FMeshConversionContext& Context, const FSkelMeshRenderSection& Section, UE::Mutable::Private::FMesh& OutResult)
	{
		MUTABLE_CPUPROFILER_SCOPE(MeshConversion_SkinWeightProfiles);

		using namespace UE::Mutable::Private;

		const USkeletalMesh* SkeletalMesh = Context.SkeletalMesh.Get();

		const TArray<FSkinWeightProfileInfo>& ProfilesInfo = SkeletalMesh->GetSkinWeightProfiles();
		if (ProfilesInfo.IsEmpty())
		{
			return;
		}

		// Bone indices and weights have the same format as the skin buffer of the section. The number of influences
		// may differ: the skin buffer rounds it up, while the profiles store the influences actually used by the LOD.
		const FSkinWeightVertexBuffer* OriginalSkinBuffer = Context.OriginalLOD->GetSkinWeightVertexBuffer();
		const uint32 MaxBoneInfluences = OriginalSkinBuffer->GetMaxBoneInfluences();
		const bool bUse16BitBoneIndex = OriginalSkinBuffer->Use16BitBoneIndex();
		const bool bUse16BitBoneWeight = OriginalSkinBuffer->Use16BitBoneWeight();

		if (MaxBoneInfluences == 0 || MaxBoneInfluences > MAX_uint8)
		{
			return;
		}

		const uint32 SectionBeginVertex = Section.BaseVertexIndex;
		const uint32 SectionNumVertices = Section.GetNumVertices();
		const uint32 SectionEndVertex = SectionBeginVertex + SectionNumVertices;

		auto AddProfile = [&](const FSkinWeightProfileInfo& ProfileInfo, uint32 NumBoneInfluences) -> FSkinWeightProfile&
		{
			FSkinWeightProfile& Profile = OutResult.SkinWeightProfiles.AddDefaulted_GetRef();
			Profile.Name = ProfileInfo.Name;
			Profile.bDefaultProfile = ProfileInfo.DefaultProfile.GetValue();
			Profile.DefaultProfileFromLODIndex = static_cast<int8>(ProfileInfo.DefaultProfileFromLODIndex.GetValue());
			Profile.NumBoneInfluences = static_cast<uint8>(NumBoneInfluences);
			Profile.bUse16BitBoneIndex = bUse16BitBoneIndex;
			Profile.bUse16BitBoneWeight = bUse16BitBoneWeight;

			return Profile;
		};

		// Scratch. LOD vertex index and source influence offset of the vertices of the section.
		TArray<TPair<uint32, uint32>> SectionVertices;
		// Scratch. Result influence offset for each source influence offset, MAX_uint32 if not used by the section.
		TArray<uint32> SourceToResultInfluenceOffset;
		// Scratch. Source influence offset for each result influence offset.
		TArray<uint32> UniqueSourceInfluenceOffsets;

		for (const FSkinWeightProfileInfo& ProfileInfo : ProfilesInfo)
		{
			if (!Context.DataLOD)
			{
				// Descriptor. Only the metadata is required. Streamed LODs only have the profile names resident, so assume
				// any profile present in the LOD overrides vertices of the section. All the sections end up in the same LOD
				// and the metadata is only used to know which profiles the LOD has. The number of influences of the profile
				// is not resident either, use the one of the skin buffer.
				if (SectionNumVertices > 0 && Context.OriginalLOD->SkinWeightProfilesData.ContainsProfile(ProfileInfo.Name))
				{
					AddProfile(ProfileInfo, MaxBoneInfluences);
				}

				continue;
			}

			const FRuntimeSkinWeightProfileData* ProfileData = Context.DataLOD->SkinWeightProfilesData.GetOverrideData(ProfileInfo.Name);
			if (!ProfileData || ProfileData->VertexIndexToInfluenceOffset.IsEmpty())
			{
				continue;
			}

			// Validate the data before reading from it.
			const uint32 NumBoneInfluences = ProfileData->NumWeightsPerVertex;
			if (NumBoneInfluences == 0 || NumBoneInfluences > MaxBoneInfluences)
			{
				UE_LOGF(LogMutable, Warning, "Invalid number of influences in SkinWeightProfile [%ls] found in LOD [%d] of SkeletalMesh [%ls]. The profile will be ignored.",
					*ProfileInfo.Name.ToString(), Context.LODIndex, *SkeletalMesh->GetName());
				continue;
			}

			const int32 BoneIndicesStride = static_cast<int32>(NumBoneInfluences) * (bUse16BitBoneIndex ? 2 : 1);
			const int32 BoneWeightsStride = static_cast<int32>(NumBoneInfluences) * (bUse16BitBoneWeight ? 2 : 1);

			const int32 NumSourceWeights = ProfileData->BoneIDs.Num() / BoneIndicesStride;

			const bool bValidFormat =
				ProfileData->BoneIDs.Num() % BoneIndicesStride == 0 &&
				ProfileData->BoneWeights.Num() % BoneWeightsStride == 0 &&
				ProfileData->BoneWeights.Num() / BoneWeightsStride == NumSourceWeights;

			if (!bValidFormat)
			{
				UE_LOGF(LogMutable, Warning, "Invalid SkinWeightProfile [%ls] data found in LOD [%d] of SkeletalMesh [%ls]. The profile will be ignored.",
					*ProfileInfo.Name.ToString(), Context.LODIndex, *SkeletalMesh->GetName());
				continue;
			}

			SectionVertices.Reset();

			for (const TPair<uint32, uint32>& VertexInfluence : ProfileData->VertexIndexToInfluenceOffset)
			{
				if (VertexInfluence.Key >= SectionBeginVertex && VertexInfluence.Key < SectionEndVertex)
				{
					check(VertexInfluence.Value < (uint32)NumSourceWeights);

					SectionVertices.Emplace(VertexInfluence.Key, VertexInfluence.Value);
				}
			}

			// Same as compile time conversion, do not add profiles that do not override any vertex of the section.
			if (SectionVertices.IsEmpty())
			{
				continue;
			}

			SectionVertices.Sort([](const TPair<uint32, uint32>& A, const TPair<uint32, uint32>& B) { return A.Key < B.Key; });

			FSkinWeightProfile& Profile = AddProfile(ProfileInfo, NumBoneInfluences);
			Profile.VertexIndexToInfluenceOffset.Reserve(SectionVertices.Num());

			// Only keep the unique influences referenced by the section, in order of first use.
			SourceToResultInfluenceOffset.Init(MAX_uint32, NumSourceWeights);
			UniqueSourceInfluenceOffsets.Reset();

			for (const TPair<uint32, uint32>& VertexInfluence : SectionVertices)
			{
				const uint32 SourceInfluenceOffset = VertexInfluence.Value;

				uint32& ResultInfluenceOffset = SourceToResultInfluenceOffset[SourceInfluenceOffset];
				if (ResultInfluenceOffset == MAX_uint32)
				{
					ResultInfluenceOffset = static_cast<uint32>(UniqueSourceInfluenceOffsets.Num());
					UniqueSourceInfluenceOffsets.Add(SourceInfluenceOffset);
				}

				Profile.VertexIndexToInfluenceOffset.Emplace(VertexInfluence.Key - SectionBeginVertex, ResultInfluenceOffset);
			}

			// Allocate the exact size once the number of unique influences is known.
			const int32 NumResultWeights = UniqueSourceInfluenceOffsets.Num();
			Profile.BoneIDs.SetNumUninitialized(NumResultWeights * BoneIndicesStride);
			Profile.BoneWeights.SetNumUninitialized(NumResultWeights * BoneWeightsStride);

			const uint8* SourceBoneIDs = ProfileData->BoneIDs.GetData();
			const uint8* SourceBoneWeights = ProfileData->BoneWeights.GetData();

			uint8* ResultBoneIDs = Profile.BoneIDs.GetData();
			uint8* ResultBoneWeights = Profile.BoneWeights.GetData();

			for (const uint32 SourceInfluenceOffset : UniqueSourceInfluenceOffsets)
			{
				FMemory::Memcpy(ResultBoneIDs, SourceBoneIDs + SourceInfluenceOffset * BoneIndicesStride, BoneIndicesStride);
				FMemory::Memcpy(ResultBoneWeights, SourceBoneWeights + SourceInfluenceOffset * BoneWeightsStride, BoneWeightsStride);

				ResultBoneIDs += BoneIndicesStride;
				ResultBoneWeights += BoneWeightsStride;
			}
		}
	}

	void ExtractSkeletalMeshSection(TNotNull<FMeshConversionContext*> Context, int32 SectionIndex, EMutableMeshConversionFlags ConversionFlags, TNotNull<UE::Mutable::Private::FMesh*> OutResult)
	{
		MUTABLE_CPUPROFILER_SCOPE(MeshConversion);

		using namespace UE::Mutable::Private;

		const int32 LODIndex = Context->LODIndex;
		USkeletalMesh *const SkeletalMesh = Context->SkeletalMesh.Get();

		if (!Context->OriginalLOD->RenderSections.IsValidIndex(SectionIndex) ||
			Context->OriginalLOD->RenderSections[SectionIndex].bDisabled)
		{
			return;
		}
	
		const FSkelMeshRenderSection& Section = Context->OriginalLOD->RenderSections[SectionIndex];
		
		const bool bIgnoreSkinning = EnumHasAnyFlags(ConversionFlags, EMutableMeshConversionFlags::IgnoreSkinning);
		const bool bIgnorePhysics = bIgnoreSkinning || EnumHasAnyFlags(ConversionFlags, EMutableMeshConversionFlags::IgnorePhysics);
		const bool bIgnoreMorphs = EnumHasAnyFlags(ConversionFlags, EMutableMeshConversionFlags::IgnoreMorphs);
		const bool bIgnoreTexCoords = EnumHasAnyFlags(ConversionFlags, EMutableMeshConversionFlags::IgnoreTexCoords);

		OutResult->MeshIDPrefix = UINT32_MAX;
		
		if (!bIgnoreSkinning)
		{
			MUTABLE_CPUPROFILER_SCOPE(MeshConversion_Skeleton)
			USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
			if (!Skeleton)
			{
				ensure(false);
				return;
			}

			OutResult->SkeletonObjects.Add(UE::Tasks::MakeCompletedTask<TStrongObjectPtr<USkeleton>>(TStrongObjectPtr<USkeleton>(Skeleton)));

			// Create the skeleton, poses, and BoneMap for this mesh
			TManagedPtr<FSkeleton> MutableSkeleton = 
					MakeManaged<FSkeleton>();
			OutResult->SetSkeleton(MutableSkeleton);

			const bool bHasUnifiedBoneMap = Context->OriginalLOD->HasUnifiedBoneMap();

			const TConstArrayView<uint16> BoneMap = bHasUnifiedBoneMap
					? Context->OriginalLOD->GetUnifiedBoneMap()
					: TConstArrayView<uint16>(Section.BoneMap);

			const int32 NumBonesInBoneMap = BoneMap.Num();

			const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetRefSkeleton();

			// The unified BoneMap is the union of the bones used by all LODs, but RequiredBones is not
			// updated to account for it. Bones removed from this LOD by bone reduction still have an entry
			// in the BoneMap, so add them and their parents to be able to resolve all of its entries.
			TArray<FBoneIndexType> UnifiedRequiredBones;
			TConstArrayView<uint16> RequiredBones = Context->OriginalLOD->RequiredBones;

			if (bHasUnifiedBoneMap)
			{
				UnifiedRequiredBones = Context->OriginalLOD->RequiredBones;
				UnifiedRequiredBones.Reserve(UnifiedRequiredBones.Num() + NumBonesInBoneMap);

				for (const uint16 BoneMapBoneIndex : BoneMap)
				{
					UnifiedRequiredBones.AddUnique(BoneMapBoneIndex);
				}

				// Parents must come before their children to compose the ref pose matrices below.
				RefSkeleton.EnsureParentsExistAndSort(UnifiedRequiredBones);

				RequiredBones = UnifiedRequiredBones;
			}

			const int32 NumRequiredBones = RequiredBones.Num();
			OutResult->SetBonePoseCount(NumRequiredBones);

			MutableSkeleton->BoneNames.Reserve(NumRequiredBones);
			MutableSkeleton->BoneParents.Reserve(NumRequiredBones);

			TArray<FBoneIdOrIndex> MutableBoneMap;
			MutableBoneMap.SetNum(NumBonesInBoneMap);

			TArray<FMatrix> ComposedRefPoseMatrices;
			ComposedRefPoseMatrices.SetNum(NumRequiredBones);

			const TArray<FMeshBoneInfo>& RefBoneInfo = RefSkeleton.GetRefBoneInfo();
			for (int32 BoneIndex = 0; BoneIndex < NumRequiredBones; ++BoneIndex)
			{
				const int32 RefSkeletonBoneIndex = RequiredBones[BoneIndex];

				const FMeshBoneInfo& BoneInfo = RefBoneInfo[RefSkeletonBoneIndex];
				const int32 ParentBoneIndex = RequiredBones.Find(BoneInfo.ParentIndex);

				FBoneIdOrIndex MutableBoneIndex;
				MutableBoneIndex.Index = MutableSkeleton->AddBone(BoneInfo.Name, ParentBoneIndex);

				// BoneMap: Convert RefSkeletonBoneIndex to BoneId
				const int32 BoneMapIndex = BoneMap.Find(RefSkeletonBoneIndex);
				if (BoneMapIndex != INDEX_NONE)
				{
					MutableBoneMap[BoneMapIndex] = MutableBoneIndex;
				}

				if (ParentBoneIndex >= 0)
				{
					ComposedRefPoseMatrices[BoneIndex] = SkeletalMesh->GetRefPoseMatrix(RefSkeletonBoneIndex) * ComposedRefPoseMatrices[ParentBoneIndex];
				}
				else
				{
					ComposedRefPoseMatrices[BoneIndex] = SkeletalMesh->GetRefPoseMatrix(RefSkeletonBoneIndex);
				}

				// Set bone pose
				FTransform3f BoneTransform;
				BoneTransform.SetFromMatrix(FMatrix44f(ComposedRefPoseMatrices[BoneIndex]));

				EBoneUsageFlags BoneUsageFlags = EBoneUsageFlags::None;
				EnumAddFlags(BoneUsageFlags, BoneMapIndex != INDEX_NONE ? EBoneUsageFlags::Skinning : EBoneUsageFlags::None);
				EnumAddFlags(BoneUsageFlags, ParentBoneIndex == INDEX_NONE ? EBoneUsageFlags::Root : EBoneUsageFlags::None);

				OutResult->SetBonePose(BoneIndex, MutableBoneIndex, BoneTransform, BoneUsageFlags);
			}

			OutResult->SetBoneMap(MutableBoneMap);
		}

		if (!bIgnoreSkinning)
		{
			for (int32 SocketIndex = 0; SocketIndex < SkeletalMesh->NumSockets(); ++SocketIndex)
			{
				const USkeletalMeshSocket* Socket = SkeletalMesh->GetSocketByIndex(SocketIndex);
				check(Socket);

				FMeshSocket MutableSocket;
				MutableSocket.SocketName = Socket->SocketName;
				MutableSocket.BoneName = Socket->BoneName;
				MutableSocket.RelativeLocation = Socket->RelativeLocation;
				MutableSocket.RelativeRotation = Socket->RelativeRotation;
				MutableSocket.RelativeScale = Socket->RelativeScale;
				MutableSocket.bForceAlwaysAnimated = Socket->bForceAlwaysAnimated;

				OutResult->Sockets.Add(MutableSocket);
			}
		}

		// Physics
		TObjectPtr<UPhysicsAsset> PhysicsAsset = SkeletalMesh->GetPhysicsAsset();
		if (!bIgnorePhysics && PhysicsAsset && OutResult->GetSkeleton())
		{
			TManagedPtr<FPhysicsBody> PhysicsBody = UnrealConversionUtils::CreatePhysicsBodyForMesh(*PhysicsAsset, *OutResult);

			if (PhysicsBody)
			{
				OutResult->SetPhysicsBody(PhysicsBody);
				OutResult->PhysicsAssets.Emplace(UE::Tasks::MakeCompletedTask<TStrongObjectPtr<UPhysicsAsset>>(TStrongObjectPtr<UPhysicsAsset>(PhysicsAsset.Get())));

				// Set Physics usage flag
				const int32 NumBodySetups = PhysicsBody->GetBodyCount();
				for (int32 BodyIndex = 0; BodyIndex < NumBodySetups; ++BodyIndex)
				{
					const int32 PoseIndex = OutResult->Skeleton->BoneNames.Find(PhysicsBody->BodiesBoneNames[BodyIndex]); // Bone Poses are 1 : 1 with the skeleton bones
					check(PoseIndex != INDEX_NONE);
					EnumAddFlags(OutResult->BonePoses[PoseIndex].BoneUsageFlags, EBoneUsageFlags::Physics);
				}
			}
		}
		
		{
			// Mesh data
			int32 FirstVertexIndex = Section.BaseVertexIndex;
			int32 VertexCount = Section.GetNumVertices();

			FMeshBufferSet& Vertices = OutResult->GetVertexBuffers();
			if (!Context->DataLOD)
			{
				EnumAddFlags(Vertices.Flags, EMeshBufferSetFlags::IsDescriptor);
			}

			Vertices.SetElementCount(VertexCount, EMemoryInitPolicy::Zeroed);
			Vertices.SetBufferCount(5);

			int32 CurrentVertexBuffer = 0;

			// Position buffer
			{	
				MUTABLE_CPUPROFILER_SCOPE(MeshConversion_Positions)
				MeshBufferUtils::SetupVertexPositionsBuffer(CurrentVertexBuffer, Vertices);

				if (Context->DataLOD)
				{
					int32 ElementSize = Vertices.Buffers[CurrentVertexBuffer].ElementSize;
					const uint8* SourceVertexData = ((const uint8*)Context->DataLOD->StaticVertexBuffers.PositionVertexBuffer.GetVertexData()) + FirstVertexIndex * ElementSize;

					check(ElementSize * (FirstVertexIndex + VertexCount) <= Context->DataLOD->StaticVertexBuffers.PositionVertexBuffer.GetAllocatedSize());
					FMemory::Memcpy(Vertices.GetBufferData(CurrentVertexBuffer), SourceVertexData, ElementSize * VertexCount);

				}

				++CurrentVertexBuffer;
			}

			// Tangent buffer
			{
				MUTABLE_CPUPROFILER_SCOPE(MeshConversion_Tangent)

				bool bIsHighPrecision = Context->OriginalLOD->StaticVertexBuffers.StaticMeshVertexBuffer.GetUseHighPrecisionTangentBasis();

				const EMeshBufferSemantic Semantics[2] = { EMeshBufferSemantic::Tangent, EMeshBufferSemantic::Normal };
				const int32 SemanticIndices[2] = { 0, 0 };
				const int32 Components[2] = { 4, 4 };
				EMeshBufferFormat Formats[2] = { EMeshBufferFormat::PackedDirS8, EMeshBufferFormat::PackedDirS8_W_TangentSign };
				int32 Offsets[2] = { 0, 4 };
				int32 ElementSize = 8;

				if (bIsHighPrecision)
				{
					// Not really supported
					ensure(false);
					Formats[0] = EMeshBufferFormat::Int16;
					Formats[1] = EMeshBufferFormat::Int16;
					Offsets[1] = 8;
					ElementSize = 16;
				}
				Vertices.SetBuffer(CurrentVertexBuffer, ElementSize, 2, Semantics, SemanticIndices, Formats, Components, Offsets);

				if (Context->DataLOD)
				{
					const uint8* SourceVertexData = ((const uint8*)Context->DataLOD->StaticVertexBuffers.StaticMeshVertexBuffer.GetTangentData()) + FirstVertexIndex * ElementSize;

					check((int32)ElementSize * (FirstVertexIndex + VertexCount) <= Context->DataLOD->StaticVertexBuffers.StaticMeshVertexBuffer.GetTangentSize());
					FMemory::Memcpy(Vertices.GetBufferData(CurrentVertexBuffer), SourceVertexData, ElementSize * VertexCount);
				}

				++CurrentVertexBuffer;
			}

			// Texture coords buffer
			if (!bIgnoreTexCoords)
			{
				MUTABLE_CPUPROFILER_SCOPE(MeshConversion_TexCoords)

				int32 NumTexCoords = Context->OriginalLOD->GetNumTexCoords();

				constexpr int32 MaxChannelCount = 4;
				EMeshBufferSemantic Semantics[MaxChannelCount];
				int32 SemanticIndices[MaxChannelCount];
				EMeshBufferFormat Formats[MaxChannelCount];
				int32 Components[MaxChannelCount];
				int32 Offsets[MaxChannelCount];

				int32 UVSize = Context->OriginalLOD->StaticVertexBuffers.StaticMeshVertexBuffer.GetUseFullPrecisionUVs() ? 8 : 4;
				const int32 ElementSize = UVSize * NumTexCoords;

				for (int32 UV = 0; UV < NumTexCoords; ++UV)
				{
					Semantics[UV] = EMeshBufferSemantic::TexCoords;
					SemanticIndices[UV] = UV;
					Formats[UV] = (UVSize == 8) ? EMeshBufferFormat::Float32 : EMeshBufferFormat::Float16;
					Components[UV] = 2;
					Offsets[UV] = UVSize * UV;
				}
				Vertices.SetBuffer(CurrentVertexBuffer, ElementSize, NumTexCoords, Semantics, SemanticIndices, Formats, Components, Offsets);

				if (Context->DataLOD)
				{
					check(Context->OriginalLOD->StaticVertexBuffers.StaticMeshVertexBuffer.GetUseFullPrecisionUVs() == Context->DataLOD->StaticVertexBuffers.StaticMeshVertexBuffer.GetUseFullPrecisionUVs());
					const uint8* SourceVertexData = ((const uint8*)Context->DataLOD->StaticVertexBuffers.StaticMeshVertexBuffer.GetTexCoordData()) + FirstVertexIndex * UVSize * NumTexCoords;
					check(UVSize * NumTexCoords * (FirstVertexIndex + VertexCount) <= Context->DataLOD->StaticVertexBuffers.StaticMeshVertexBuffer.GetTexCoordSize());

					FMemory::Memcpy(Vertices.GetBufferData(CurrentVertexBuffer), SourceVertexData, Vertices.Buffers[CurrentVertexBuffer].ElementSize * VertexCount);
				}

				++CurrentVertexBuffer;
			}

			// Skin buffer
			if (!bIgnoreSkinning)
			{
				if (Section.MaxBoneInfluences > 0)
				{
					MUTABLE_CPUPROFILER_SCOPE(MeshConversion_Skin)

					const FSkinWeightVertexBuffer* OriginalSkinBuffer = Context->OriginalLOD->GetSkinWeightVertexBuffer();
					const int32 MaxBoneIndexTypeSizeBytes = OriginalSkinBuffer->GetBoneIndexByteSize();
					const int32 MaxBoneWeightTypeSizeBytes = OriginalSkinBuffer->GetBoneWeightByteSize();
					const int32 MaxBonesPerVertex = OriginalSkinBuffer->GetMaxBoneInfluences();
					MeshBufferUtils::SetupSkinBuffer(CurrentVertexBuffer, MaxBoneIndexTypeSizeBytes, MaxBoneWeightTypeSizeBytes, MaxBonesPerVertex, Vertices);

					if (Context->DataLOD)
					{
						const FSkinWeightVertexBuffer* SkinBuffer = Context->DataLOD->GetSkinWeightVertexBuffer();
						switch (SkinBuffer->GetBoneInfluenceType())
						{
						case GPUSkinBoneInfluenceType::DefaultBoneInfluence:
						{
							int32 ElementSize = Vertices.Buffers[CurrentVertexBuffer].ElementSize;
							const uint8* SourceVertexData = ((const uint8*)SkinBuffer->GetDataVertexBuffer()->GetWeightData()) + FirstVertexIndex * ElementSize;

							check(ElementSize * (FirstVertexIndex + VertexCount) <= (int32)SkinBuffer->GetVertexDataSize());

							FMemory::Memcpy(Vertices.GetBufferData(CurrentVertexBuffer), SourceVertexData, ElementSize * VertexCount);
							break;
						}
						case GPUSkinBoneInfluenceType::UnlimitedBoneInfluence:
						{
							check(SkinBuffer->GetVariableBonesPerVertex());

							int32 ElementSize = Vertices.Buffers[CurrentVertexBuffer].ElementSize;
							uint8* DestVertexData = Vertices.GetBufferData(CurrentVertexBuffer);
							FMemory::Memzero(DestVertexData, VertexCount * ElementSize);

							const uint8* SourceVertexData = (const uint8*)SkinBuffer->GetDataVertexBuffer()->GetWeightData();
							const FSkinWeightLookupVertexBuffer* LookUpVertexBuffer = SkinBuffer->GetLookupVertexBuffer();
							for (int32 VertexIndex = 0; VertexIndex < VertexCount; ++VertexIndex)
							{
								uint32 WeightOffset = 0;
								uint32 InfluenceCount = 0;
								SkinBuffer->GetVertexInfluenceOffsetCount(FirstVertexIndex + VertexIndex, WeightOffset, InfluenceCount);

								// Bone indices
								int32 SourceIndicesDataSize = InfluenceCount * MaxBoneIndexTypeSizeBytes;
								FMemory::Memcpy(DestVertexData, SourceVertexData + WeightOffset, SourceIndicesDataSize);
								DestVertexData += MaxBonesPerVertex * MaxBoneIndexTypeSizeBytes;


								// Weights
								int32 SourceWeightDataSize = InfluenceCount * MaxBoneWeightTypeSizeBytes;
								FMemory::Memcpy(DestVertexData, SourceVertexData + WeightOffset + SourceIndicesDataSize, SourceWeightDataSize);
								DestVertexData += MaxBonesPerVertex * MaxBoneWeightTypeSizeBytes;
							}

							check((int32)(DestVertexData - Vertices.GetBufferData(CurrentVertexBuffer)) == (int32)(VertexCount * ElementSize));
							break;
						}
						default:
							unimplemented();
							break;
						}
					}

					++CurrentVertexBuffer;
				}
			}

			// SkinWeightProfiles
			if (!bIgnoreSkinning && Section.MaxBoneInfluences > 0)
			{
				ConvertSkinWeightProfiles(*Context, Section, *OutResult);
			}

			// Color buffer
			if (Context->OriginalLOD->StaticVertexBuffers.ColorVertexBuffer.GetNumVertices() > 0)
			{
				MUTABLE_CPUPROFILER_SCOPE(MeshConversion_Color)

				MeshBufferUtils::SetupVertexColorBuffer(CurrentVertexBuffer, Vertices);

				if (Context->DataLOD)
				{
					const FColorVertexBuffer& ColorBuffer = Context->DataLOD->StaticVertexBuffers.ColorVertexBuffer;
					
					int32 ElementSize = Vertices.Buffers[CurrentVertexBuffer].ElementSize;
					const uint8* SourceVertexData = ((const uint8*)ColorBuffer.GetVertexData()) + FirstVertexIndex * ElementSize;

					check(ElementSize * (FirstVertexIndex + VertexCount) <= (int32)ColorBuffer.GetAllocatedSize());
					check(ElementSize == ColorBuffer.GetStride());

					FMemory::Memcpy(Vertices.GetBufferData(CurrentVertexBuffer), SourceVertexData, ElementSize * VertexCount);
				}

				++CurrentVertexBuffer;
			}


			// Indices
			{
				MUTABLE_CPUPROFILER_SCOPE(MeshConversion_Indices)

				int32 FirstIndexIndex = Section.BaseIndex;
				int32 IndexCount = Section.NumTriangles * 3;
				int32 ElementSize = Context->OriginalLOD->MultiSizeIndexContainer.GetDataTypeSize();

				FMeshBufferSet& Indices = OutResult->GetIndexBuffers();
				
				if (!Context->DataLOD)
				{
					EnumAddFlags(Indices.Flags, EMeshBufferSetFlags::IsDescriptor);
				}

				Indices.SetBufferCount(1);
				Indices.SetElementCount(IndexCount);
				constexpr int32 ChannelCount = 1;
				const EMeshBufferSemantic Semantics[ChannelCount] = { EMeshBufferSemantic::VertexIndex };
				const int32 SemanticIndices[ChannelCount] = { 0 };
				EMeshBufferFormat Formats[ChannelCount] = { ElementSize == 4 ? EMeshBufferFormat::UInt32 : EMeshBufferFormat::UInt16 };
				const int32 Components[ChannelCount] = { 1 };
				const int32 Offsets[ChannelCount] = { 0 };
				Indices.SetBuffer(0, ElementSize, ChannelCount, Semantics, SemanticIndices, Formats, Components, Offsets);


				if (Context->DataLOD)
				{
					const uint8* SourceData = (const uint8*)Context->DataLOD->MultiSizeIndexContainer.GetIndexBuffer()->GetPointerTo(FirstIndexIndex);
					uint8* TargetData = Indices.GetBufferData(0);

					if (FirstVertexIndex == 0)
					{
						FMemory::Memcpy(TargetData, SourceData, IndexCount * ElementSize);
					}
					else
					{
						// Apply vertex offset
						switch (ElementSize)
						{
						case 2:
							for (int32 Index = 0; Index < IndexCount; ++Index)
							{
								const uint16* Source = ((const uint16*)SourceData) + Index;
								uint16* Target = ((uint16*)TargetData) + Index;
								check(*Source >= FirstVertexIndex);
								*Target = *Source - FirstVertexIndex;
							}
							break;
						case 4:
							for (int32 Index = 0; Index < IndexCount; ++Index)
							{
								const uint32* Source = ((const uint32*)SourceData) + Index;
								uint32* Target = ((uint32*)TargetData) + Index;
								check(*Source >= uint32(FirstVertexIndex));
								*Target = *Source - FirstVertexIndex;
							}
							break;
						default:
							// Index size not implemented
							break;
						}
					}
				}
			}

			if (!bIgnoreMorphs)
			{
				FMorphTargetVertexInfoBuffers* MorphTargetBuffers = nullptr;
				if (Context->DataLOD && Context->DataLOD->MorphTargetVertexInfoBuffers.IsMorphCPUDataValid())
				{
					MorphTargetBuffers = &Context->DataLOD->MorphTargetVertexInfoBuffers;
				}

				SetMorphData(
					OutResult, SkeletalMesh,
					LODIndex, SectionIndex,
					(int32)Section.BaseVertexIndex, (int32)Section.NumVertices, (int32)Context->OriginalLOD->GetNumVertices(),
					MorphTargetBuffers, Context->DataLOD != nullptr);

				if (EnumHasAnyFlags(ConversionFlags, EMutableMeshConversionFlags::AddMorphsAsRealTime))
				{
					for (EMorphUsageFlags& UsageFlags : OutResult->Morph.UsageFlagsPerMorph)
					{
						EnumAddFlags(UsageFlags, EMorphUsageFlags::RealTime);
					}
				}
			}

			OutResult->EnsureSurfaceData();
			if (OutResult->Surfaces.Num())
			{
				int32 MaterialIndex = Section.MaterialIndex;

				const FSkeletalMeshLODInfo* SourceLODInfo = SkeletalMesh->GetLODInfo(Context->LODIndex);
				if (SourceLODInfo && SourceLODInfo->LODMaterialMap.IsValidIndex(SectionIndex) && SourceLODInfo->LODMaterialMap[SectionIndex] != INDEX_NONE)
				{
					MaterialIndex = SourceLODInfo->LODMaterialMap[SectionIndex];
				}

				check(OutResult->Surfaces.Num() == 1);
				OutResult->Surfaces[0].Id = MaterialIndex;
				OutResult->Surfaces[0].bCastShadow = Section.bCastShadow;
				OutResult->Surfaces[0].bRecomputeTangent = Section.bRecomputeTangent;
				OutResult->Surfaces[0].RecomputeTangentsVertexMaskChannel = UE::Mutable::Private::SkeletalMeshConversionUtils::ConvertRecomputeTangentsVertexMaskChannel(Section.RecomputeTangentsVertexMaskChannel);
			}

			// Cloth
			if (!bIgnoreSkinning)
			{
				FSkeletalMeshVertexClothBuffer& ClothVertexBuffer = Context->OriginalLOD->ClothVertexBuffer;

				const TArray<FClothBufferIndexMapping>& SectionClothIndexMappings = ClothVertexBuffer.GetClothIndexMapping();

				const bool bHasClothData = SectionClothIndexMappings.IsValidIndex(SectionIndex);
				
				UClothingAssetBase* ClothingAsset = SkeletalMesh->GetClothingAsset(Section.ClothingData.AssetGuid);
				if (bHasClothData && ClothingAsset)
				{
					OutResult->ClothSections[0].ClothingAsset = UE::Tasks::MakeCompletedTask<TStrongObjectPtr<UClothingAssetBase>>(TStrongObjectPtr<UClothingAssetBase>(ClothingAsset));
					OutResult->ClothSections[0].AssetLODIndex = Section.ClothingData.AssetLodIndex;

					const FClothBufferIndexMapping& SectionClothIndexMapping = ClothVertexBuffer.GetClothIndexMapping()[SectionIndex];
					
					uint32 FirstClothVertexNextSection = ClothVertexBuffer.GetNumVertices();
					for (int32 MappingIndex = SectionIndex + 1; MappingIndex < SectionClothIndexMappings.Num(); ++MappingIndex)
					{
						const int32 MappingOffset = SectionClothIndexMappings[MappingIndex].MappingOffset;
						if (MappingOffset)
						{
							FirstClothVertexNextSection = MappingOffset;
							break;
						}
					}

					const uint32 NumClothVertex = FirstClothVertexNextSection - SectionClothIndexMapping.MappingOffset;
					const uint32 NumInfluences = SectionClothIndexMapping.LODBiasStride / Section.NumVertices;

					uint32 NumClothLOD = NumClothVertex / (NumInfluences * Section.NumVertices);
					if (NumClothLOD > 1)
					{
						NumClothLOD = 1;
						UE_LOGF(LogMutable, Error, "\"Mappings to Same LOD\" only supported in Ray Tracing \"Cloth LODBias Mode\" option for [%ls] Skeletal Mesh", *SkeletalMesh->GetName());
					}

					if (Context->DataLOD)
					{
						uint32 NumVertices = SectionClothIndexMapping.LODBiasStride * NumClothLOD;

						OutResult->ClothSections[0].Data.SetNumUninitialized(NumVertices);
						FMemory::Memcpy(OutResult->ClothSections[0].Data.GetData(), &Context->DataLOD->ClothVertexBuffer.MappingData(SectionClothIndexMapping.MappingOffset), NumVertices * sizeof(FMeshToMeshVertData));
					}
				}
			}
		}

		// Asset User Data
		for (UAssetUserData* AssetUserData : *SkeletalMesh->GetAssetUserDataArray())
		{
			OutResult->AssetUserData.Add(UE::Tasks::MakeCompletedTask<TStrongObjectPtr<UAssetUserData>>(TStrongObjectPtr<UAssetUserData>(AssetUserData)));
		}
	}

	UE::Tasks::FTask LaunchLoadSkeletalMeshLODRenderDataTask(TSharedPtr<FMeshConversionContext> Context)
	{
		USkeletalMesh* SkeletalMesh = Context->SkeletalMesh.Get();

#if WITH_EDITOR
		if (!ensure(!SkeletalMesh->IsCompiling()))
		{
			return UE::Tasks::MakeCompletedTask<void>();
		}
#endif

		return UE::Tasks::Launch(TEXT("SkeletalMeshLoadTask"),
		[
			Context
		]()
		{
			const int32 LODIndex = Context->LODIndex;
			USkeletalMesh *const SkeletalMesh = Context->SkeletalMesh.Get();

#if WITH_EDITOR
			const bool bNeedsCPUData = true;
#else
			const bool bNeedsCPUData = SkeletalMesh->NeedCPUData(LODIndex);
#endif

			if (Context->OriginalLOD->bStreamedDataInlined && bNeedsCPUData)
			{
				Context->DataLOD = Context->OriginalLOD;
			}
			else if (Context->OriginalLOD->StreamingBulkData.CanLoadFromDisk())
			{
				MUTABLE_CPUPROFILER_SCOPE(MeshStreaming);

				UE::Tasks::FTaskEvent LoadedEvent(TEXT("MutableMeshParamLoadCompleted"));
				UE::Tasks::AddNested(LoadedEvent);

				const int32 NumRenderSections = Context->OriginalLOD->RenderSections.Num();
				Context->StreamedLOD.RenderSections.SetNum(NumRenderSections);

				for (int32 SectionIndex = 0; SectionIndex < NumRenderSections; ++SectionIndex)
				{
					const FSkelMeshRenderSection& OriginalSection = Context->OriginalLOD->RenderSections[SectionIndex];
					FSkelMeshRenderSection& StreamedSection = Context->StreamedLOD.RenderSections[SectionIndex];

					if (OriginalSection.HasClothingData())
					{
						StreamedSection.ClothMappingDataLODs.SetNum(1);
						StreamedSection.ClothMappingDataLODs[0].SetNum(1);
					}
				}

				FBulkDataIORequestCallBack RequestCallback =
				[
					LoadedEvent,
					SkeletalMesh,
					WeakContext = Context.ToWeakPtr(),
					LODIndex
				](bool bWasCancelled, IBulkDataIORequest* IORequest) mutable -> void
				{
					uint8* BulkData = IORequest->GetReadResults();

					ON_SCOPE_EXIT
					{
						LoadedEvent.Trigger();
						FMemory::Free(BulkData);
					};

					if (!bWasCancelled)
					{
						check(BulkData != nullptr);	

						TSharedPtr<FMeshConversionContext> Context = WeakContext.Pin();
						if (Context)
						{
							MUTABLE_CPUPROFILER_SCOPE(MeshStreamingSerialization);

							FMemoryReaderView Ar(TArrayView<uint8>(BulkData, IORequest->GetSize()), true);

							constexpr uint8 DummyStripFlags = 0;
							const bool bForceKeepCPUResources = false;
							const bool bNeedsCPUAccess = false;
							Context->StreamedLOD.SerializeStreamedData(Ar, SkeletalMesh, LODIndex, DummyStripFlags, bNeedsCPUAccess, bForceKeepCPUResources);

							if (!Ar.IsError() && !Ar.IsCriticalError())
							{
								Context->DataLOD = &Context->StreamedLOD;
							}
							else
							{
								UE_LOGF(LogMutable, Error, "Error in SerializeStreamedData LOD %d Data from Skeletal Mesh %ls.", LODIndex, *SkeletalMesh->GetName());
								Context->bLoadError = true;
							}
						}
						else
						{
							check(false); // Context is owned by the conversion task. It should be always valid.
						}
					}
					else
					{
						UE_LOGF(LogMutable, Warning, "Request for LOD %d Data from Skeletal Mesh %ls failed or was cancelled.", LODIndex, *SkeletalMesh->GetName());

						if (TSharedPtr<FMeshConversionContext> Context = WeakContext.Pin())
						{
							Context->bLoadError = true;
						}
					}

				};

				Context->Request.Reset(Context->OriginalLOD->StreamingBulkData.CreateStreamingRequest(EAsyncIOPriorityAndFlags::AIOP_High, &RequestCallback, nullptr) );
			}
		});
	}

	int32 FindSectionAtLOD(USkeletalMesh& SkeletalMesh, int32 BaseLODIndex, int32 BaseSectionIndex, int32 LODBias)
	{
		const int32 TargetLODIndex = BaseLODIndex + LODBias;
		if (TargetLODIndex < 0 || TargetLODIndex >= SkeletalMesh.GetLODNum())
		{
			return INDEX_NONE;
		}

		const FSkeletalMeshRenderData* RenderData = SkeletalMesh.GetResourceForRendering();
		if (!RenderData || !RenderData->LODRenderData.IsValidIndex(BaseLODIndex) ||
			!RenderData->LODRenderData[BaseLODIndex].RenderSections.IsValidIndex(BaseSectionIndex))
		{
			return INDEX_NONE;
		}

		if (LODBias == 0)
		{
			return BaseSectionIndex;
		}

		const FSkeletalMeshLODInfo* SourceLODInfo = SkeletalMesh.GetLODInfo(BaseLODIndex);
		const FSkeletalMeshLODInfo* TargetLODInfo = SkeletalMesh.GetLODInfo(BaseLODIndex + LODBias);
		if (!SourceLODInfo || !TargetLODInfo)
		{
			return INDEX_NONE;
		}

		const int32 SourceMaterialIndex = SourceLODInfo->LODMaterialMap.IsValidIndex(BaseSectionIndex) && SourceLODInfo->LODMaterialMap[BaseSectionIndex] != INDEX_NONE ?
			SourceLODInfo->LODMaterialMap[BaseSectionIndex] :
			RenderData->LODRenderData[BaseLODIndex].RenderSections[BaseSectionIndex].MaterialIndex;

		const FSkeletalMeshLODRenderData& TargetLODRenderData = RenderData->LODRenderData[TargetLODIndex];

		const int32 NumSections = TargetLODRenderData.RenderSections.Num();
		for (int32 Index = 0; Index < NumSections; ++Index)
		{
			const int32 MaterialIndex = TargetLODInfo->LODMaterialMap.IsValidIndex(Index) && TargetLODInfo->LODMaterialMap[Index] != INDEX_NONE ?
				TargetLODInfo->LODMaterialMap[Index] :
				TargetLODRenderData.RenderSections[Index].MaterialIndex;

			// Note: This maps mesh sections across LODs by MaterialSlot. If two mesh sections within a LOD use the same MaterialSlot it will return the first one.
			if (MaterialIndex == SourceMaterialIndex)
			{
				return Index;
			}
		}

		return INDEX_NONE;
	}

	UE::Tasks::FTask ConvertSkeletalMeshFromRuntimeData(USkeletalMesh* SkeletalMesh, int32 BaseLODIndex, int32 BaseSectionIndex, int32 LODBias, uint8 ConversionFlags, TFunction<void(UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FMesh>, bool)> ResultCallback)
	{
		MUTABLE_CPUPROFILER_SCOPE(ConvertSkeletalMeshFromRuntimeData);

		UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FMesh> Result = UE::Mutable::Private::MakeManaged<UE::Mutable::Private::FMesh>();

		if (!SkeletalMesh)
		{
			ResultCallback(Result, false);
			return UE::Tasks::MakeCompletedTask<void>();
		}
		
		const int32 LODIndex = BaseLODIndex + LODBias;
		const int32 SectionIndex = FindSectionAtLOD(*SkeletalMesh, BaseLODIndex, BaseSectionIndex, LODBias);
		if (SectionIndex == INDEX_NONE)
		{
			ResultCallback(Result, false);
			return UE::Tasks::MakeCompletedTask<void>();
		}

		TSharedPtr<FMeshConversionContext> Context = MakeShared<FMeshConversionContext>();
		Context->SkeletalMesh = TStrongObjectPtr(SkeletalMesh);
		Context->LODIndex = LODIndex;
		Context->OriginalLOD = &SkeletalMesh->GetResourceForRendering()->LODRenderData[Context->LODIndex];

		UE::Tasks::FTask SkeletalMeshLoadRenderDataTask = LaunchLoadSkeletalMeshLODRenderDataTask(Context);
		
		return UE::Tasks::Launch( TEXT("MutableRuntimeMeshConversionTask"),
		[Context, SectionIndex, ConversionFlags = (EMutableMeshConversionFlags)ConversionFlags, Result, ResultCallback = MoveTemp(ResultCallback)]()
		{
			MUTABLE_CPUPROFILER_SCOPE(MeshConversion);

			const int32 LODIndex = Context->LODIndex;
			USkeletalMesh *const SkeletalMesh = Context->SkeletalMesh.Get();
			
			if (Context->bLoadError)
			{
				// Reporting an error aborts the Mutable operation that requested it.
				if (CVarMutableFailOnParameterReadError.GetValueOnAnyThread())
				{
					UE_LOGF(LogMutable, Warning, "Failed to read skeletal mesh parameter [%ls] data, aborting operation.", *SkeletalMesh->GetName());
					ResultCallback(nullptr, true);
				}
				else
				{
					UE_LOGF(LogMutable, Warning, "Failed to read skeletal mesh parameter [%ls] data, using an empty mesh.", *SkeletalMesh->GetName());
					ResultCallback(Result, false);
				}

				return;
			}

			if (!Context->DataLOD)
			{
				if (Context->OriginalLOD->bStreamedDataInlined && !SkeletalMesh->NeedCPUData(LODIndex))
				{
					UE_LOGF(LogMutable, Error, "Unable to read LOD %d Data from the CPU. Enable bAllowCPUAccess on the Skeletal Mesh %ls.", LODIndex, *SkeletalMesh->GetName());
				}
				else if (Context->OriginalLOD->StreamingBulkData.CanLoadFromDisk())
				{
					UE_LOGF(LogMutable, Error, "Unable to load LOD %d Data from Skeletal Mesh %ls.", LODIndex, *SkeletalMesh->GetName());
				}
				else
				{
					UE_LOGF(LogMutable, Error,
						"Unable to load LOD %d for Skeletal Mesh %ls. Ensure SKM LOD settings are compatible with the LOD settings of the Customizable Object.",
						LODIndex,
						*SkeletalMesh->GetName());
				}

				ResultCallback(Result, false);
				return;
			}

			ExtractSkeletalMeshSection(Context.Get(), SectionIndex, ConversionFlags, Result.Get());
			ResultCallback(Result, false);
		},
		UE::Tasks::Prerequisites(SkeletalMeshLoadRenderDataTask));
	}
	
	UE::Tasks::FTask ConvertSkeletalMeshFromRuntimeData(USkeletalMesh* SkeletalMesh, int32 LODBegin, int32 LODEnd, int32 GeometryLODBegin, int32 GeometryLODEnd, uint8 ConversionFlags, TFunction<void(UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FSkeletalMesh>, bool)> ResultCallback)
	{
		MUTABLE_CPUPROFILER_SCOPE(ConvertSkeletalMeshFromRuntimeData_LODRange);

		using namespace UE::Mutable::Private;

		TManagedPtr<FSkeletalMesh> Result = MakeManaged<FSkeletalMesh>();

		if (!SkeletalMesh)
		{
			ResultCallback(Result, false);
			return UE::Tasks::MakeCompletedTask<void>();
		}
		
		// One context per converted LOD. Only written by SkeletalMeshConvertTask, read once all conversions are done.
		TSharedRef<TArray<TSharedPtr<FMeshConversionContext>>> Contexts = MakeShared<TArray<TSharedPtr<FMeshConversionContext>>>();

		UE::Tasks::FTask SkeletalMeshConvertTask = UE::Tasks::Launch(TEXT("SkeletalMeshConvertTask"),
		[
			SkeletalMesh = TStrongObjectPtr(SkeletalMesh), 
			LODBegin, LODEnd,
			GeometryLODBegin, GeometryLODEnd,
			ConversionFlags,
			Result,
			Contexts
		]()
		{
			// Overlay Material
			{
				if (UMaterialInterface* OverlayMaterial = SkeletalMesh->GetOverlayMaterial())
				{
					TManagedPtr<UE::Mutable::Private::FMaterial> PassthroughOverlayMaterial = MakeManaged<UE::Mutable::Private::FMaterial>();
					PassthroughOverlayMaterial->PassthroughObject = UE::Tasks::MakeCompletedTask<TStrongObjectPtr<UMaterialInterface>>(TStrongObjectPtr<UMaterialInterface>(OverlayMaterial));

					Result->OverlayMaterial.Set<TManagedPtr<const UE::Mutable::Private::FMaterial>>(PassthroughOverlayMaterial);
				}

				Result->OverlayMaterialMaxDrawDistance = SkeletalMesh->GetOverlayMaterialMaxDrawDistance();
			}
			
			// Post process animation blueprint
			{
				TManagedPtr<const UE::Mutable::Private::FAnimClass> PostProcessAnimClass;
				if (UClass* PostProcessAnimBlueprint = SkeletalMesh->GetPostProcessAnimBlueprint())
				{
					TManagedPtr<UE::Mutable::Private::FAnimClass> PassthroughPostProcessAnimClass = MakeManaged<UE::Mutable::Private::FAnimClass>();
					PassthroughPostProcessAnimClass->PassthroughObject = UE::Tasks::MakeCompletedTask<TStrongObjectPtr<UClass>>(TStrongObjectPtr<UClass>(PostProcessAnimBlueprint));
					PostProcessAnimClass = PassthroughPostProcessAnimClass;
				}

				Result->PostProcessAnimClass.Set<TManagedPtr<const UE::Mutable::Private::FAnimClass>>(PostProcessAnimClass);
				Result->PostProcessAnimLODThreshold = SkeletalMesh->GetPostProcessAnimGraphLODThreshold();
			}

			Result->LODs.SetNum(LODEnd);
			for (int32 LODIndex = LODBegin; LODIndex < LODEnd; ++LODIndex)
			{
				if (!SkeletalMesh->GetResourceForRendering()->LODRenderData.IsValidIndex(LODIndex))
				{
					continue;
				}

				TSharedPtr<FMeshConversionContext> Context = MakeShared<FMeshConversionContext>();
				Context->SkeletalMesh = SkeletalMesh;
				Context->LODIndex = LODIndex;
				Context->OriginalLOD = &SkeletalMesh->GetResourceForRendering()->LODRenderData[Context->LODIndex];
				Contexts->Add(Context);

				UE::Tasks::FTask SkeletalMeshLoadRenderDataTask;
				if (LODIndex >= GeometryLODBegin && LODIndex < GeometryLODEnd)
				{
					SkeletalMeshLoadRenderDataTask = LaunchLoadSkeletalMeshLODRenderDataTask(Context);
				}
				else
				{
					SkeletalMeshLoadRenderDataTask = UE::Tasks::MakeCompletedTask<void>();
				}

				UE::Tasks::AddNested(UE::Tasks::Launch(TEXT("MutableRuntimeMeshLODConversionTask"),
				[
					Result,
					Context,
					GeometryLODBegin,
					GeometryLODEnd,
					ConversionFlags = (EMutableMeshConversionFlags)ConversionFlags 
				]()
				{
					MUTABLE_CPUPROFILER_SCOPE(MeshConversion);

					const int32 LODIndex = Context->LODIndex;
					USkeletalMesh *const SkeletalMesh = Context->SkeletalMesh.Get();

					int32 NumRenderSections = Context->OriginalLOD->RenderSections.Num();
					if (LODIndex >= GeometryLODBegin && LODIndex < GeometryLODEnd)
					{
						if (Context->bLoadError)
						{
							return;
						}

						if (!Context->DataLOD)
						{
							if (Context->OriginalLOD->bStreamedDataInlined && !SkeletalMesh->NeedCPUData(LODIndex))
							{
								UE_LOGF(LogMutable, Error, "Unable to read LOD %d Data from the CPU. Enable bAllowCPUAccess on the Skeletal Mesh %ls.", LODIndex, *SkeletalMesh->GetName());
							}
							else if (Context->OriginalLOD->StreamingBulkData.CanLoadFromDisk())
							{
								UE_LOGF(LogMutable, Error, "Unable to read LOD %d Data from Skeletal Mesh %ls.", LODIndex, *SkeletalMesh->GetName());
							}
							else
							{
								UE_LOGF(LogMutable, Error,
									"Unable to load LOD %d for Skeletal Mesh %ls. Ensure SKM LOD settings are compatible with the LOD settings of the Customizable Object.",
									LODIndex,
									*SkeletalMesh->GetName());
							}
							
							return;
						}
					}

					TManagedPtr<FLOD> MutableLOD = MakeManaged<FLOD>();

					MutableLOD->Meshes.SetNum(NumRenderSections);

					for (int32 SectionIndex = 0; SectionIndex < NumRenderSections; ++SectionIndex)
					//ParallelFor(NumRenderSections,
					//[
					//	Context,
					//	ConversionFlags,
					//	&MutableLOD
					//](int32 SectionIndex)
					{
						TManagedPtr<FMesh> MutableMesh = MakeManaged<FMesh>();
						ExtractSkeletalMeshSection(Context.Get(), SectionIndex, ConversionFlags, MutableMesh.Get());

						MutableLOD->Meshes[SectionIndex] = MutableMesh;
					}
					//);

					Result->LODs[LODIndex] = MutableLOD;
				},
				UE::Tasks::Prerequisites(SkeletalMeshLoadRenderDataTask)));
			}
		});

		const TArray<FSkeletalMaterial>& Materials = SkeletalMesh->GetMaterials();

		for (int32 MaterialIndex = 0; MaterialIndex < Materials.Num(); ++MaterialIndex)
		{
			const FSkeletalMaterial& Material = Materials[MaterialIndex];

			TManagedPtr<UE::Mutable::Private::FMaterial> PassthroughMaterial = MakeManaged<UE::Mutable::Private::FMaterial>(); 
			PassthroughMaterial->PassthroughObject = UE::Tasks::MakeCompletedTask<TStrongObjectPtr<UMaterialInterface>>(TStrongObjectPtr<UMaterialInterface>(Material.MaterialInterface));

			Result->MaterialSlotMaterials.Emplace(TInPlaceType<TManagedPtr<const UE::Mutable::Private::FMaterial>>{}, PassthroughMaterial);

			// Slots without an overlay material keep the default address 0, which produces no material.
			TVariant<FCacheAddress, TManagedPtr<const UE::Mutable::Private::FMaterial>>& SlotOverlayMaterial = Result->MaterialSlotOverlayMaterials.AddDefaulted_GetRef();
			if (Material.OverlayMaterialInterface)
			{
				TManagedPtr<UE::Mutable::Private::FMaterial> PassthroughSlotOverlayMaterial = MakeManaged<UE::Mutable::Private::FMaterial>();
				PassthroughSlotOverlayMaterial->PassthroughObject = UE::Tasks::MakeCompletedTask<TStrongObjectPtr<UMaterialInterface>>(TStrongObjectPtr<UMaterialInterface>(Material.OverlayMaterialInterface));

				SlotOverlayMaterial.Set<TManagedPtr<const UE::Mutable::Private::FMaterial>>(PassthroughSlotOverlayMaterial);
			}

			Result->MaterialSlotNames.Add(Material.MaterialSlotName);
			Result->MaterialSlotIds.Add(MaterialIndex);
			
			UE::Mutable::Private::FMutableMeshUVChannelInfo& UVChannelDensities = Result->MaterialSlotUVChannelDensities.AddDefaulted_GetRef();
			if (Material.UVChannelData.bInitialized)
			{
				UVChannelDensities.bOverrideDensities = Material.UVChannelData.bOverrideDensities;

				for (int32 UVIndex = 0; UVIndex < TEXSTREAM_MAX_NUM_UVCHANNELS; ++UVIndex)
				{
					UVChannelDensities.Densities[UVIndex] = Material.UVChannelData.LocalUVDensities[UVIndex];
				}
			}
		}

		return UE::Tasks::Launch(TEXT("SkeletalMeshConvertResultTask"),
			[SkeletalMesh = TStrongObjectPtr(SkeletalMesh), Contexts, Result, ResultCallback = MoveTemp(ResultCallback)]()
			{
				const bool bLoadError = Contexts->ContainsByPredicate([](const TSharedPtr<FMeshConversionContext>& Context) { return Context->bLoadError; });

				// Release the contexts (and their streamed LOD data) now instead of when the task is destroyed.
				Contexts->Empty();

				if (bLoadError)
				{
					// Reporting an error aborts the Mutable operation that requested it.
					if (CVarMutableFailOnParameterReadError.GetValueOnAnyThread())
					{
						UE_LOGF(LogMutable, Warning, "Failed to read skeletal mesh parameter [%ls] data, aborting operation.", *SkeletalMesh->GetName());
						ResultCallback(nullptr, true);
					}
					else
					{
						UE_LOGF(LogMutable, Warning, "Failed to read skeletal mesh parameter [%ls] data, using an empty mesh.", *SkeletalMesh->GetName());
						ResultCallback(Result, false);
					}

					return;
				}

				ResultCallback(Result, false);
			},
			UE::Tasks::Prerequisites(SkeletalMeshConvertTask),
			UE::Tasks::ETaskPriority::Inherit,
			UE::Tasks::EExtendedTaskPriority::Inline);
	}


	void PropagateBoneUsageFlagsThroughMeshPose(UE::Mutable::Private::FMesh& Mesh)
	{
		if (!Mesh.Skeleton)
		{
			return;
		}

		const int32 NumBonePoses = Mesh.BonePoses.Num();
		check(NumBonePoses == Mesh.Skeleton->GetNumBones());

		for (int32 PoseIndex = NumBonePoses - 1; PoseIndex >= 0; --PoseIndex)
		{
			const UE::Mutable::Private::EBoneUsageFlags BoneUsageFlags = Mesh.BonePoses[PoseIndex].BoneUsageFlags;

			constexpr UE::Mutable::Private::EBoneUsageFlags FlagsToPropagate =
				UE::Mutable::Private::EBoneUsageFlags::Skinning | UE::Mutable::Private::EBoneUsageFlags::Physics | UE::Mutable::Private::EBoneUsageFlags::Deform;
			if (EnumHasAnyFlags(BoneUsageFlags, FlagsToPropagate))
			{
				const UE::Mutable::Private::EBoneUsageFlags ParentPropagationFlags =
					(EnumHasAnyFlags(BoneUsageFlags, UE::Mutable::Private::EBoneUsageFlags::Skinning)
						? UE::Mutable::Private::EBoneUsageFlags::SkinningParent : UE::Mutable::Private::EBoneUsageFlags::None) |
					(EnumHasAnyFlags(BoneUsageFlags, UE::Mutable::Private::EBoneUsageFlags::Physics)
						? UE::Mutable::Private::EBoneUsageFlags::PhysicsParent : UE::Mutable::Private::EBoneUsageFlags::None) |
					(EnumHasAnyFlags(BoneUsageFlags, UE::Mutable::Private::EBoneUsageFlags::Deform)
						? UE::Mutable::Private::EBoneUsageFlags::DeformParent : UE::Mutable::Private::EBoneUsageFlags::None);

				int32 ParentPoseIndex = Mesh.Skeleton->BoneParents[PoseIndex]; // Bone Poses are 1 : 1 with the skeleton bones
				while (ParentPoseIndex != INDEX_NONE)
				{
					if (EnumHasAllFlags(Mesh.BonePoses[ParentPoseIndex].BoneUsageFlags, ParentPropagationFlags))
					{
						break;
					}

					EnumAddFlags(Mesh.BonePoses[ParentPoseIndex].BoneUsageFlags, ParentPropagationFlags);

					ParentPoseIndex = Mesh.Skeleton->BoneParents[ParentPoseIndex];
				}
			}
		}
	}


	UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FPhysicsBody> CreatePhysicsBodyForMesh(const UPhysicsAsset& PhysicsAsset, const UE::Mutable::Private::FMesh& Mesh)
	{
		const TArray<TObjectPtr<USkeletalBodySetup>>& BodySetups = PhysicsAsset.SkeletalBodySetups;
		const int32 NumBodySetups = BodySetups.Num();

		TArray<int32> ActiveBodySetups;
		ActiveBodySetups.Reserve(NumBodySetups);

		check(Mesh.Skeleton);

		for (int32 BodyIndex = 0; BodyIndex < NumBodySetups; ++BodyIndex)
		{
			const TObjectPtr<USkeletalBodySetup>& BodySetup = BodySetups[BodyIndex];
			if (ensure(BodySetup))
			{
				const int32 BoneIndex = Mesh.Skeleton->BoneNames.Find(BodySetup->BoneName);
				if (BoneIndex != INDEX_NONE)
				{
					ActiveBodySetups.Add(BodyIndex);
				}
			}
		}

		if (ActiveBodySetups.IsEmpty())
		{
			return nullptr;
		}

		UE::Mutable::Private::TManagedPtr<UE::Mutable::Private::FPhysicsBody> PhysicsBody =
			UE::Mutable::Private::MakeManaged<UE::Mutable::Private::FPhysicsBody>();

		const int32 NumActiveBodySetups = ActiveBodySetups.Num();
		PhysicsBody->SetBodyCount(NumActiveBodySetups);

		auto GetKBodyElemFlags = [](const FKShapeElem& KElem) -> uint32
			{
				uint8 ElemCollisionEnabled = static_cast<uint8>(KElem.GetCollisionEnabled());

				uint32 Flags = static_cast<uint32>(ElemCollisionEnabled);
				Flags = Flags | (static_cast<uint32>(KElem.GetContributeToMass()) << 8);

				return Flags;
			};

		for (int32 BodyIndex = 0; BodyIndex < NumActiveBodySetups; ++BodyIndex)
		{
			const TObjectPtr<USkeletalBodySetup>& BodySetup = BodySetups[ActiveBodySetups[BodyIndex]];

			PhysicsBody->SetBody(BodyIndex, BodySetup->BoneName);

			const int32 NumSpheres = BodySetup->AggGeom.SphereElems.Num();
			PhysicsBody->SetSphereCount(BodyIndex, NumSpheres);

			for (int32 I = 0; I < NumSpheres; ++I)
			{
				const FKSphereElem& SphereElem = BodySetup->AggGeom.SphereElems[I];
				PhysicsBody->SetSphere(BodyIndex, I, FVector3f(SphereElem.Center), SphereElem.Radius);

				const FString ElemName = SphereElem.GetName().ToString();
				PhysicsBody->SetSphereName(BodyIndex, I, StringCast<ANSICHAR>(*ElemName).Get());
				PhysicsBody->SetSphereFlags(BodyIndex, I, GetKBodyElemFlags(SphereElem));
			}

			const int32 NumBoxes = BodySetup->AggGeom.BoxElems.Num();
			PhysicsBody->SetBoxCount(BodyIndex, NumBoxes);

			for (int32 I = 0; I < NumBoxes; ++I)
			{
				const FKBoxElem& BoxElem = BodySetup->AggGeom.BoxElems[I];
				PhysicsBody->SetBox(BodyIndex, I,
					FVector3f(BoxElem.Center),
					FQuat4f(BoxElem.Rotation.Quaternion()),
					FVector3f(BoxElem.X, BoxElem.Y, BoxElem.Z));

				const FString KElemName = BoxElem.GetName().ToString();
				PhysicsBody->SetBoxName(BodyIndex, I, StringCast<ANSICHAR>(*KElemName).Get());
				PhysicsBody->SetBoxFlags(BodyIndex, I, GetKBodyElemFlags(BoxElem));
			}

			const int32 NumConvex = BodySetup->AggGeom.ConvexElems.Num();
			PhysicsBody->SetConvexCount(BodyIndex, NumConvex);
			for (int32 I = 0; I < NumConvex; ++I)
			{
				const FKConvexElem& ConvexElem = BodySetup->AggGeom.ConvexElems[I];

				// Convert to FVector3f
				TArray<FVector3f> VertexData;
				VertexData.SetNumUninitialized(ConvexElem.VertexData.Num());
				for (int32 Elem = VertexData.Num() - 1; Elem >= 0; --Elem)
				{
					VertexData[Elem] = FVector3f(ConvexElem.VertexData[Elem]);
				}

				PhysicsBody->SetConvexMesh(BodyIndex, I,
					TArrayView<const FVector3f>(VertexData.GetData(), ConvexElem.VertexData.Num()),
					TArrayView<const int32>(ConvexElem.IndexData.GetData(), ConvexElem.IndexData.Num()));

				PhysicsBody->SetConvexTransform(BodyIndex, I, FTransform3f(ConvexElem.GetTransform()));

				const FString KElemName = ConvexElem.GetName().ToString();
				PhysicsBody->SetConvexName(BodyIndex, I, StringCast<ANSICHAR>(*KElemName).Get());
				PhysicsBody->SetConvexFlags(BodyIndex, I, GetKBodyElemFlags(ConvexElem));
			}

			const int32 NumSphyls = BodySetup->AggGeom.SphylElems.Num();
			PhysicsBody->SetSphylCount(BodyIndex, NumSphyls);

			for (int32 I = 0; I < NumSphyls; ++I)
			{
				const FKSphylElem& SphylElem = BodySetup->AggGeom.SphylElems[I];
				PhysicsBody->SetSphyl(BodyIndex, I,
					FVector3f(SphylElem.Center),
					FQuat4f(SphylElem.Rotation.Quaternion()),
					SphylElem.Radius, SphylElem.Length);

				const FString KElemName = SphylElem.GetName().ToString();
				PhysicsBody->SetSphylName(BodyIndex, I, StringCast<ANSICHAR>(*KElemName).Get());
				PhysicsBody->SetSphylFlags(BodyIndex, I, GetKBodyElemFlags(SphylElem));
			}

			const int32 NumTaperedCapsules = BodySetup->AggGeom.TaperedCapsuleElems.Num();
			PhysicsBody->SetTaperedCapsuleCount(BodyIndex, NumTaperedCapsules);

			for (int32 I = 0; I < NumTaperedCapsules; ++I)
			{
				const FKTaperedCapsuleElem& TaperedCapsuleElem = BodySetup->AggGeom.TaperedCapsuleElems[I];
				PhysicsBody->SetTaperedCapsule(BodyIndex, I,
					FVector3f(TaperedCapsuleElem.Center),
					FQuat4f(TaperedCapsuleElem.Rotation.Quaternion()),
					TaperedCapsuleElem.Radius0, TaperedCapsuleElem.Radius1, TaperedCapsuleElem.Length);

				const FString KElemName = TaperedCapsuleElem.GetName().ToString();
				PhysicsBody->SetTaperedCapsuleName(BodyIndex, I, StringCast<ANSICHAR>(*KElemName).Get());
				PhysicsBody->SetTaperedCapsuleFlags(BodyIndex, I, GetKBodyElemFlags(TaperedCapsuleElem));
			}
		}

		return PhysicsBody;
	}
}
