// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/SkeletalMeshConversionUtils.h"

#include "MuR/SkeletalMesh.h"
#include "MuR/LOD.h"
#include "MuR/Mesh.h"
#include "MuR/MeshBufferSet.h"
#include "MuR/MeshBufferUtils.h"
#include "MuR/MeshPrivate.h"
#include "MuR/MutableTrace.h"
#include "MuR/OpMeshMerge.h"
#include "MuR/Platform.h"
#include "MuR/ParallelExecutionUtils.h"
#include "MuR/MutableRuntimeModule.h"
#include "MuR/SkeletalMeshHalfEdgeBuilder.h"

#include "Algo/AnyOf.h"
#include "Algo/Sort.h"
#include "Async/ParallelFor.h"
#include "GPUSkinCache.h"
#include "HAL/IConsoleManager.h"
#include "RHIFeatureLevel.h"
#include "Templates/Greater.h"

#include "UObject/StrongObjectPtr.h"
#include "Containers/Map.h"
#include "GPUSkinVertexFactory.h"
#include "HAL/IConsoleManager.h"
#include "MeshUVChannelInfo.h"

#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Animation/MorphTarget.h"

#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/PositionVertexBuffer.h"
#include "Rendering/StaticMeshVertexBuffer.h"
#include "Rendering/MorphTargetVertexCodec.h"

static TAutoConsoleVariable<bool> CVarRollbackStreamingLODInitAcceptsPartialMesh(
	TEXT("Mutable.Rollback.StreamingLODInitAcceptsPartialMesh"),
	true,
	TEXT("If true, streaming a LOD in only requires the streamed Mutable mesh to contain the requested LOD. If false, the streamed mesh must have as many LODs as the render data, which meshes generated from skeletal mesh parameters never have."),
	ECVF_Default);

namespace UE::Mutable::Private
{
namespace SkeletalMeshConversionUtils
{
	static_assert(static_cast<uint8>(ERecomputeTangentsVertexMaskChannel::Red) == static_cast<uint8>(ESkinVertexColorChannel::Red));
	static_assert(static_cast<uint8>(ERecomputeTangentsVertexMaskChannel::Green) == static_cast<uint8>(ESkinVertexColorChannel::Green));
	static_assert(static_cast<uint8>(ERecomputeTangentsVertexMaskChannel::Blue) == static_cast<uint8>(ESkinVertexColorChannel::Blue));
	static_assert(static_cast<uint8>(ERecomputeTangentsVertexMaskChannel::None) == static_cast<uint8>(ESkinVertexColorChannel::None));

	ERecomputeTangentsVertexMaskChannel ConvertRecomputeTangentsVertexMaskChannel(ESkinVertexColorChannel Channel)
	{
		// Alpha is not supported by the skin cache, it is the same value as None.
		return static_cast<ERecomputeTangentsVertexMaskChannel>(FMath::Min(static_cast<uint8>(Channel), static_cast<uint8>(ESkinVertexColorChannel::None)));
	}

	ESkinVertexColorChannel ConvertRecomputeTangentsVertexMaskChannel(ERecomputeTangentsVertexMaskChannel Channel)
	{
		return static_cast<ESkinVertexColorChannel>(Channel);
	}

	/**
	 * Initializes the static mesh vertex buffers object provided with the data found on the mutable buffers
	 * @param OutVertexBuffers - The Unreal's vertex buffers container to be updated with the mutable data.
	 * @param NumVertices - The amount of vertices on the buffer
	 * @param NumTexCoords - The amount of texture coordinates
	 * @param bUseFullPrecisionUVs - Determines if we want to use or not full precision UVs
	 * @param bUseFullPrecisionTangentBasis - Determines if we want to use or not full precision Tangent Basis
	 * @param bNeedCPUAccess - Determines if CPU access is required
	 * @param InMutablePositionData - Mutable position data buffer
	 * @param InMutableTangentData - Mutable tangent data buffer
	 * @param InMutableTextureData - Mutable texture data buffer
	 */
	void FStaticMeshVertexBuffers_InitWithMutableData(
		FStaticMeshVertexBuffers& OutVertexBuffers,
		const int32 NumVertices,
		const int32 NumTexCoords,
		const bool bUseFullPrecisionUVs,
		const bool bUseFullPrecisionTangentBasis,
		const bool bNeedCPUAccess,
		const void* InMutablePositionData,
		const void* InMutableTangentData,
		const void* InMutableTextureData)
	{
		// positions
		OutVertexBuffers.PositionVertexBuffer.Init(NumVertices, bNeedCPUAccess);
		FMemory::Memcpy(OutVertexBuffers.PositionVertexBuffer.GetVertexData(), InMutablePositionData, NumVertices * OutVertexBuffers.PositionVertexBuffer.GetStride());

		// tangent and texture coords

		check(!OutVertexBuffers.StaticMeshVertexBuffer.IsInitialized() || OutVertexBuffers.StaticMeshVertexBuffer.GetUseFullPrecisionUVs() == bUseFullPrecisionUVs); // If already initialized to full precision, it must not change.
		OutVertexBuffers.StaticMeshVertexBuffer.SetUseFullPrecisionUVs(bUseFullPrecisionUVs);

		check(!OutVertexBuffers.StaticMeshVertexBuffer.IsInitialized() || OutVertexBuffers.StaticMeshVertexBuffer.GetUseHighPrecisionTangentBasis() == bUseFullPrecisionTangentBasis); // If already initialized to full precision, it must not change.
		OutVertexBuffers.StaticMeshVertexBuffer.SetUseHighPrecisionTangentBasis(bUseFullPrecisionTangentBasis);

		OutVertexBuffers.StaticMeshVertexBuffer.Init(NumVertices, NumTexCoords, bNeedCPUAccess);
		FMemory::Memcpy(OutVertexBuffers.StaticMeshVertexBuffer.GetTangentData(), InMutableTangentData, OutVertexBuffers.StaticMeshVertexBuffer.GetTangentSize());
		FMemory::Memcpy(OutVertexBuffers.StaticMeshVertexBuffer.GetTexCoordData(), InMutableTextureData, OutVertexBuffers.StaticMeshVertexBuffer.GetTexCoordSize());
	}


	/**
	 * Initializes the color vertex buffers object provided with the data found on the mutable buffers
	 * @param OutVertexBuffers - The Unreal's vertex buffers container to be updated with the mutable data.
	 * @param NumVertices - The amount of vertices on the buffer
	 * @param InMutableColorData - Mutable color data buffer
	 */
	void FColorVertexBuffers_InitWithMutableData(
		FStaticMeshVertexBuffers& OutVertexBuffers,
		const int32 NumVertices,
		const void* InMutableColorData
	)
	{
		// positions
		OutVertexBuffers.ColorVertexBuffer.Init(NumVertices);
		FMemory::Memcpy(OutVertexBuffers.ColorVertexBuffer.GetVertexData(), InMutableColorData, NumVertices * OutVertexBuffers.ColorVertexBuffer.GetStride());
	}


	/**
	 * Initializes the skin vertex buffers object provided with the data found on the mutable buffers
	 * @param OutVertexWeightBuffer - The Unreal's vertex buffers container to be updated with the mutable data.
	 * @param NumVertices - The amount of vertices on the buffer
	 * @param NumBoneInfluences - The amount of bone influences on the buffer
	 * @param bNeedCPUAccess - Determines if CPU access is required
	 * @param InMutableData - Mutable data buffer
	 */
	void FSkinWeightVertexBuffer_InitWithMutableData(
		FSkinWeightVertexBuffer& OutVertexWeightBuffer,
		const int32 NumVertices,
		const int32 NumBoneInfluences,
		const bool bNeedCPUAccess,
		const void* InMutableData,
		const uint32 BoneIndexSizeSource,
		const uint32 BoneWeightSizeSource,
		const bool bIsStreaming)
	{
		MUTABLE_CPUPROFILER_SCOPE(InitSkinWeightVertexBuffer);

		OutVertexWeightBuffer.SetNeedsCPUAccess(bNeedCPUAccess);

		check(BoneIndexSizeSource == 1 || BoneIndexSizeSource == 2);
		check(BoneWeightSizeSource == 1 || BoneWeightSizeSource == 2);

		FSkinWeightDataVertexBuffer* VertexBuffer = OutVertexWeightBuffer.GetDataVertexBuffer();

		if (!bIsStreaming) // Changing formats or MaxBoneInfluences when streaming mesh LODs will result in corrupted cached data, artifacts and potential GPU crashes.
		{
			OutVertexWeightBuffer.SetUse16BitBoneIndex(BoneIndexSizeSource == sizeof(uint16));
			OutVertexWeightBuffer.SetUse16BitBoneWeight(BoneWeightSizeSource == sizeof(uint16));

			VertexBuffer->SetMetaData(NumVertices, NumBoneInfluences, VertexBuffer->Use16BitBoneIndex(), VertexBuffer->Use16BitBoneWeight());
		}

		if (!NumVertices)
		{
			return;
		}

		int32 MaxBoneInfluences = VertexBuffer->GetMaxBoneInfluences();

		bool bIsVariableBonesPerVertex = VertexBuffer->GetVariableBonesPerVertex();

		if (!bIsVariableBonesPerVertex)
		{
			VertexBuffer->Init(MaxBoneInfluences * NumVertices, NumVertices);


			const int32 BoneIndexSize = OutVertexWeightBuffer.GetBoneIndexByteSize();
			const int32 BoneWeightSize = OutVertexWeightBuffer.GetBoneWeightByteSize();

			const int32 BoneIndicesStride = BoneIndexSize * MaxBoneInfluences;
			const int32 BoneWeightsStride = BoneWeightSize * MaxBoneInfluences;
			const int32 DestDataStride = BoneIndicesStride + BoneWeightsStride;

			const int32 SourceBoneIndicesStride = BoneIndexSizeSource * NumBoneInfluences;
			const int32 SourceBoneWeightsStride = BoneWeightSizeSource * NumBoneInfluences;
			const int32 SourceDataStride = SourceBoneIndicesStride + SourceBoneWeightsStride;

			const int32 NumBoneInfluencesToCopy = FMath::Min(MaxBoneInfluences, NumBoneInfluences); // SetMaxBoneInfluences might truncate MaxBoneInfluences due to project settings. 

			uint8* DestData = VertexBuffer->GetWeightData();
			const uint8* SourceData = reinterpret_cast<const uint8*>(InMutableData);

			if (BoneIndexSize == BoneIndexSizeSource &&
				BoneWeightSize == BoneWeightSizeSource)
			{
				if (MaxBoneInfluences == NumBoneInfluences)
				{
					uint32 OutVertexWeightBufferSize = VertexBuffer->GetVertexDataSize();
					FMemory::Memcpy(DestData, SourceData, OutVertexWeightBufferSize);
				}
				else
				{
					FMemory::Memzero(DestData, DestDataStride * NumVertices);

					for (int32 VertexIndex = 0; VertexIndex < NumVertices; ++VertexIndex)
					{
						FMemory::Memcpy(DestData, SourceData, BoneIndexSizeSource * NumBoneInfluencesToCopy);
						FMemory::Memcpy(DestData + BoneIndicesStride, SourceData + SourceBoneIndicesStride, BoneWeightSizeSource * NumBoneInfluencesToCopy);

						DestData += DestDataStride;
						SourceData += SourceDataStride;
					}
				}
			}
			else
			{
				FMemory::Memzero(DestData, DestDataStride * NumVertices);

				for (int32 VertexIndex = 0; VertexIndex < NumVertices; ++VertexIndex)
				{
					if (BoneIndexSize == BoneIndexSizeSource)
					{
						// Copy Indices
						FMemory::Memcpy(DestData, SourceData, BoneIndexSizeSource * NumBoneInfluencesToCopy);
					}
					else
					{
						// Convert Indices to new format
						for (int32 BoneIndex = 0; BoneIndex < NumBoneInfluencesToCopy; ++BoneIndex)
						{
							*(((uint16*)DestData) + BoneIndex) = *(SourceData + BoneIndex);
						}
					}

					DestData += BoneIndicesStride;
					SourceData += SourceBoneIndicesStride;

					// Copy Weights
					if (BoneWeightSize == BoneWeightSizeSource)
					{
						FMemory::Memcpy(DestData, SourceData, BoneWeightSizeSource * NumBoneInfluencesToCopy);
					}
					else
					{
						// Convert Weights to new format
						for (int32 BoneIndex = 0; BoneIndex < NumBoneInfluencesToCopy; ++BoneIndex)
						{
							*(((uint16*)DestData) + BoneIndex) = (*(SourceData + BoneIndex) * 257);
						}
					}

					DestData += BoneWeightsStride;
					SourceData += SourceBoneWeightsStride;
				}
			}
		}
		else // TODO: Add engine API to optimize initialization when using UnlimitedBoneInfluences.
		{
			TArray<FSkinWeightInfo> TempVertices;
			TempVertices.SetNumZeroed(NumVertices);

			const uint8* MutableData = reinterpret_cast<const uint8*>(InMutableData);
			for (int32 VertexIndex = 0; VertexIndex < NumVertices; ++VertexIndex)
			{
				FSkinWeightInfo& SkinWeightInfo = TempVertices[VertexIndex];

				// Bone indices
				if (BoneIndexSizeSource == sizeof(FBoneIndexType))
				{
					FMemory::Memcpy(&SkinWeightInfo.InfluenceBones[0], MutableData, NumBoneInfluences * BoneIndexSizeSource);
					MutableData += NumBoneInfluences * BoneIndexSizeSource;
				}
				else
				{
					for (int32 InfluenceIndex = 0; InfluenceIndex < NumBoneInfluences; ++InfluenceIndex)
					{
						SkinWeightInfo.InfluenceBones[InfluenceIndex] = static_cast<FBoneIndexType>(*MutableData);
						MutableData += BoneIndexSizeSource;
					}
				}

				// Weights
				if (BoneWeightSizeSource == sizeof(uint16))
				{
					FMemory::Memcpy(&SkinWeightInfo.InfluenceWeights[0], MutableData, NumBoneInfluences * BoneWeightSizeSource);
					MutableData += NumBoneInfluences * BoneWeightSizeSource;
				}
				else
				{
					for (int32 InfluenceIndex = 0; InfluenceIndex < NumBoneInfluences; ++InfluenceIndex)
					{
						const uint16 SourceWeight = *MutableData;
						SkinWeightInfo.InfluenceWeights[InfluenceIndex] = static_cast<uint16>((SourceWeight << 8) | SourceWeight);
						MutableData += BoneWeightSizeSource;
					}
				}
			}

			// The assignment operator actually optimizes the DataVertexBuffer
			OutVertexWeightBuffer = TempVertices;
		}
	}

	bool SetupRenderSections(
		FSkeletalMeshLODRenderData& LODResource,
		const FMesh* InMutableMesh,
		TConstArrayView<FBoneIndexType> InBoneMap)
	{
		check(InMutableMesh);

		const int32 SurfaceCount = InMutableMesh->GetSurfaceCount();
		if (SurfaceCount != LODResource.RenderSections.Num())
		{
			UE_LOGF(LogMutableCore, Error, "The amount of surfaces of the Mutable Mesh differs with the amount of RenderSections of the provided LODResource.");
			checkNoEntry();
			return false;
		}

		const FMeshBufferSet& MutableMeshVertexBuffers = InMutableMesh->GetVertexBuffers();

		// Find the number of influences from this mesh
		int32 NumBoneInfluences = 0;
		int32 boneIndexBuffer = -1;
		int32 boneIndexChannel = -1;
		MutableMeshVertexBuffers.FindChannel(EMeshBufferSemantic::BoneIndices, 0, &boneIndexBuffer, &boneIndexChannel);
		if (boneIndexBuffer >= 0 || boneIndexChannel >= 0)
		{
			MutableMeshVertexBuffers.GetChannel(boneIndexBuffer, boneIndexChannel,
				nullptr, nullptr, nullptr, &NumBoneInfluences, nullptr);
		}

		for (int32 SurfaceIndex = 0; SurfaceIndex < SurfaceCount; ++SurfaceIndex)
		{
			MUTABLE_CPUPROFILER_SCOPE(SetupRenderSections);

			int32 FirstIndex;
			int32 IndexCount;
			int32 FirstVertex;
			int32 VertexCount;
			int32 FirstBone;
			int32 BoneCount;
			InMutableMesh->GetSurface(SurfaceIndex, FirstVertex, VertexCount, FirstIndex, IndexCount, FirstBone, BoneCount);
			FSkelMeshRenderSection& Section = LODResource.RenderSections[SurfaceIndex];

			// DuplicatedVerticesBuffer is left empty. A dummy buffer would make the skin cache recompute tangents scatter
			// path read it out of bounds. Recompute tangents uses the half edge buffer instead, see SkeletalMeshHalfEdgeBuilder.

			if (!InMutableMesh->Surfaces.IsValidIndex(SurfaceIndex) || VertexCount == 0 || IndexCount == 0)
			{
				Section.bDisabled = true;
				continue; // Unreal doesn't like empty meshes
			}

			Section.BaseIndex = FirstIndex;
			Section.NumTriangles = IndexCount / 3;
			Section.BaseVertexIndex = FirstVertex;
			Section.MaxBoneInfluences = NumBoneInfluences;
			Section.NumVertices = VertexCount;
			Section.bCastShadow = InMutableMesh->Surfaces[SurfaceIndex].bCastShadow;
			Section.bRecomputeTangent = InMutableMesh->Surfaces[SurfaceIndex].bRecomputeTangent;
			Section.RecomputeTangentsVertexMaskChannel = ConvertRecomputeTangentsVertexMaskChannel(InMutableMesh->Surfaces[SurfaceIndex].RecomputeTangentsVertexMaskChannel);

			// InBoneMap contains the bones of all the sections of this LOD. Copy the bones belonging to this section.
			if (InBoneMap.IsValidIndex(FirstBone + BoneCount - 1))
			{
				Section.BoneMap.Append(&InBoneMap[FirstBone], BoneCount);
			}
			else
			{
				Section.BoneMap.Init(0, BoneCount);
			}
		}

		return true;
	}


	bool IsUseFullPrecisionUVs(const FMesh& Mesh)
	{
		int32 TexCoordsBufferIndex = -1;
		int32 TexCoordsChannelIndex = -1;
		Mesh.VertexBuffers.FindChannel(EMeshBufferSemantic::TexCoords, 0, &TexCoordsBufferIndex, &TexCoordsChannelIndex);
		if (TexCoordsBufferIndex >= 0 && TexCoordsChannelIndex >= 0)
		{
			return Mesh.VertexBuffers.Buffers[TexCoordsBufferIndex].Channels[TexCoordsChannelIndex].Format == EMeshBufferFormat::Float32;
		}

		return true;
	}


	bool IsUseFullPrecisionTangentBasis(const FMesh& Mesh)
	{
		int32 BufferIndex = -1;
		int32 ChannelIndex = -1;
		Mesh.VertexBuffers.FindChannel(EMeshBufferSemantic::Tangent, 0, &BufferIndex, &ChannelIndex);
		if (BufferIndex >= 0 && ChannelIndex >= 0)
		{
			return Mesh.VertexBuffers.Buffers[BufferIndex].Channels[ChannelIndex].Format != EMeshBufferFormat::PackedDirS8;
		}

		return false;
	}


	void InitVertexBuffersWithDummyData(
		FSkeletalMeshLODRenderData& LODResource,
		const FMesh* InMutableMesh,
		const bool bAllowCPUAccess)
	{
		MUTABLE_CPUPROFILER_SCOPE(InitVertexBuffersWithDummyData);

		const FMeshBufferSet& MutableMeshVertexBuffers = InMutableMesh->GetVertexBuffers();
		check(MutableMeshVertexBuffers.GetElementCount() > 0);

		const bool bUseFullPrecisionUVs = IsUseFullPrecisionUVs(*InMutableMesh);
		const bool bUseFullPrecisionTangentBasis = IsUseFullPrecisionTangentBasis(*InMutableMesh);

		const uint32 NumVertices = MutableMeshVertexBuffers.GetElementCount();
		const uint32 NumTexCoords = MutableMeshVertexBuffers.GetBufferChannelCount(MUTABLE_VERTEXBUFFER_TEXCOORDS);

		const uint32 DummyNumVertices = 1;

		// Static Vertex buffers
		{
			LODResource.StaticVertexBuffers.PositionVertexBuffer.Init(DummyNumVertices, bAllowCPUAccess);
			LODResource.StaticVertexBuffers.PositionVertexBuffer.SetMetaData(LODResource.StaticVertexBuffers.PositionVertexBuffer.GetStride(), NumVertices);

			// tangent and texture coords
			LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.SetUseFullPrecisionUVs(bUseFullPrecisionUVs);
			LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.SetUseHighPrecisionTangentBasis(bUseFullPrecisionTangentBasis);
			LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.Init(DummyNumVertices, NumTexCoords, bAllowCPUAccess);
			LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.SetMetaData(NumTexCoords, NumVertices, bUseFullPrecisionUVs, bUseFullPrecisionTangentBasis);
		}

		EMeshBufferFormat BoneIndexFormat = EMeshBufferFormat::None;
		int32 NumBoneInfluences = 0;
		int32 BoneIndexBuffer = -1;
		int32 BoneIndexChannel = -1;
		MutableMeshVertexBuffers.FindChannel(EMeshBufferSemantic::BoneIndices, 0, &BoneIndexBuffer, &BoneIndexChannel);
		if (BoneIndexBuffer >= 0 || BoneIndexChannel >= 0)
		{
			MutableMeshVertexBuffers.GetChannel(BoneIndexBuffer, BoneIndexChannel,
				nullptr, nullptr, &BoneIndexFormat, &NumBoneInfluences, nullptr);
		}

		EMeshBufferFormat BoneWeightFormat = EMeshBufferFormat::None;
		int32 BoneWeightBuffer = -1;
		int32 BoneWeightChannel = -1;
		MutableMeshVertexBuffers.FindChannel(EMeshBufferSemantic::BoneWeights, 0, &BoneWeightBuffer, &BoneWeightChannel);
		if (BoneWeightBuffer >= 0 || BoneWeightChannel >= 0)
		{
			MutableMeshVertexBuffers.GetChannel(BoneWeightBuffer, BoneWeightChannel,
				nullptr, nullptr, &BoneWeightFormat, nullptr, nullptr);
		}

		// Skin Weights
		{
			const bool bUse16BitBoneIndex = BoneIndexFormat == EMeshBufferFormat::UInt16;
			const bool bUse16BitBoneWeights = BoneWeightFormat == EMeshBufferFormat::NUInt16;

			LODResource.SkinWeightVertexBuffer.SetUse16BitBoneIndex(bUse16BitBoneIndex);
			LODResource.SkinWeightVertexBuffer.SetUse16BitBoneWeight(bUse16BitBoneWeights);
			LODResource.SkinWeightVertexBuffer.SetNeedsCPUAccess(bAllowCPUAccess);

			FSkinWeightDataVertexBuffer* VertexBuffer = LODResource.SkinWeightVertexBuffer.GetDataVertexBuffer();

			VertexBuffer->SetMetaData(NumVertices, NumBoneInfluences, bUse16BitBoneIndex, bUse16BitBoneWeights);

			if (VertexBuffer->GetVariableBonesPerVertex())
			{
				FSkinWeightLookupVertexBuffer* LookUpVertexBuffer = const_cast<FSkinWeightLookupVertexBuffer*>(LODResource.SkinWeightVertexBuffer.GetLookupVertexBuffer());
				LookUpVertexBuffer->SetMetaData(NumVertices);
			}
		}

		// Optional buffers
		for (int32 Buffer = MUTABLE_VERTEXBUFFER_TEXCOORDS + 1; Buffer < MutableMeshVertexBuffers.GetBufferCount(); ++Buffer)
		{
			if (MutableMeshVertexBuffers.GetBufferChannelCount(Buffer) > 0)
			{
				EMeshBufferSemantic Semantic;
				EMeshBufferFormat Format;
				int32 SemanticIndex;
				int32 ComponentCount;
				int32 Offset;
				MutableMeshVertexBuffers.GetChannel(Buffer, 0, &Semantic, &SemanticIndex, &Format, &ComponentCount, &Offset);

				// color buffer?
				if (Semantic == EMeshBufferSemantic::Color)
				{
					LODResource.StaticVertexBuffers.ColorVertexBuffer.Init(1, bAllowCPUAccess);
					LODResource.StaticVertexBuffers.ColorVertexBuffer.SetMetaData(LODResource.StaticVertexBuffers.ColorVertexBuffer.GetStride(), NumVertices);

					check(LODResource.StaticVertexBuffers.ColorVertexBuffer.GetStride() == MutableMeshVertexBuffers.GetElementSize(Buffer));
				}
			}
		}
	}


	void CopyMutableVertexBuffers(
		FSkeletalMeshLODRenderData& LODResource,
		const FMesh* MutableMesh,
		const bool bAllowCPUAccess,
		const bool bIsStreaming)

	{
		MUTABLE_CPUPROFILER_SCOPE(CopyMutableVertexBuffers);

		const FMeshBufferSet& MutableMeshVertexBuffers = MutableMesh->GetVertexBuffers();
		const int32 NumVertices = MutableMeshVertexBuffers.IsDescriptor()
			? 0
			: MutableMeshVertexBuffers.GetElementCount();

		const bool bUseFullPrecisionUVs = IsUseFullPrecisionUVs(*MutableMesh);
		const bool bUseFullPrecisionTangentBasis = IsUseFullPrecisionTangentBasis(*MutableMesh);

		const int NumTexCoords = MutableMeshVertexBuffers.GetBufferChannelCount(MUTABLE_VERTEXBUFFER_TEXCOORDS);

		FStaticMeshVertexBuffers_InitWithMutableData(
			LODResource.StaticVertexBuffers,
			NumVertices,
			NumTexCoords,
			bUseFullPrecisionUVs,
			bUseFullPrecisionTangentBasis,
			bAllowCPUAccess,
			MutableMeshVertexBuffers.GetBufferData(MUTABLE_VERTEXBUFFER_POSITION),
			MutableMeshVertexBuffers.GetBufferData(MUTABLE_VERTEXBUFFER_TANGENT),
			MutableMeshVertexBuffers.GetBufferData(MUTABLE_VERTEXBUFFER_TEXCOORDS)
		);

		EMeshBufferFormat BoneIndexFormat = EMeshBufferFormat::None;
		int32 NumBoneInfluences = 0;
		int32 BoneIndexBuffer = -1;
		int32 BoneIndexChannel = -1;
		MutableMeshVertexBuffers.FindChannel(EMeshBufferSemantic::BoneIndices, 0, &BoneIndexBuffer, &BoneIndexChannel);
		if (BoneIndexBuffer >= 0 || BoneIndexChannel >= 0)
		{
			MutableMeshVertexBuffers.GetChannel(BoneIndexBuffer, BoneIndexChannel,
				nullptr, nullptr, &BoneIndexFormat, &NumBoneInfluences, nullptr);
		}

		EMeshBufferFormat BoneWeightFormat = EMeshBufferFormat::None;
		int32 BoneWeightBuffer = -1;
		int32 BoneWeightChannel = -1;
		MutableMeshVertexBuffers.FindChannel(EMeshBufferSemantic::BoneWeights, 0, &BoneWeightBuffer, &BoneWeightChannel);
		if (BoneWeightBuffer >= 0 || BoneWeightChannel >= 0)
		{
			MutableMeshVertexBuffers.GetChannel(BoneWeightBuffer, BoneWeightChannel,
				nullptr, nullptr, &BoneWeightFormat, nullptr, nullptr);
		}

		// Init skin weight buffer
		FSkinWeightVertexBuffer_InitWithMutableData(
			LODResource.SkinWeightVertexBuffer,
			NumVertices,
			NumBoneInfluences,
			bAllowCPUAccess,
			MutableMeshVertexBuffers.GetBufferData(BoneIndexBuffer),
			GetMeshFormatData(BoneIndexFormat).SizeInBytes,
			GetMeshFormatData(BoneWeightFormat).SizeInBytes,
			bIsStreaming
		);

		// Optional buffers
		for (int32 Buffer = MUTABLE_VERTEXBUFFER_TEXCOORDS + 1; Buffer < MutableMeshVertexBuffers.GetBufferCount(); ++Buffer)
		{
			if (MutableMeshVertexBuffers.GetBufferChannelCount(Buffer) > 0)
			{
				EMeshBufferSemantic Semantic;
				EMeshBufferFormat Format;
				int32 SemanticIndex;
				int32 ComponentCount;
				int32 Offset;
				MutableMeshVertexBuffers.GetChannel(Buffer, 0, &Semantic, &SemanticIndex, &Format, &ComponentCount, &Offset);

				// color buffer?
				if (Semantic == EMeshBufferSemantic::Color)
				{
					const void* DataPtr = MutableMeshVertexBuffers.GetBufferData(Buffer);
					FColorVertexBuffers_InitWithMutableData(LODResource.StaticVertexBuffers, NumVertices, DataPtr);
					check(LODResource.StaticVertexBuffers.ColorVertexBuffer.GetStride() == MutableMeshVertexBuffers.GetElementSize(Buffer));
				}
			}
		}
	}

	void InitIndexBuffersWithDummyData(FSkeletalMeshLODRenderData& LODResource, const FMesh* InMutableMesh)
	{
		MUTABLE_CPUPROFILER_SCOPE(InitIndexBuffersWithDummyData);

		check(InMutableMesh->GetIndexBuffers().GetElementCount() > 0);

		const int32 NumIndices = InMutableMesh->GetIndexBuffers().GetElementCount();
		const int32 ElementSize = InMutableMesh->GetIndexBuffers().GetElementSize(0);

		LODResource.MultiSizeIndexContainer.CreateIndexBuffer(ElementSize);
		LODResource.MultiSizeIndexContainer.GetIndexBuffer()->SetMetaData(NumIndices);
	}

	bool CopyMutableIndexBuffers(
		FSkeletalMeshLODRenderData& LODResource,
		const FMesh* InMutableMesh,
		bool& bOutMarkRenderStateDirty,
		TOptional<TConstArrayView<int32>> RenderToMutableSectionIndexMap)
	{
		MUTABLE_CPUPROFILER_SCOPE(CopyMutableIndexBuffers);

		const int32 MutableIndexCount = InMutableMesh->GetIndexBuffers().GetElementCount();

		if (MutableIndexCount == 0)
		{
			// Copy indices from an empty buffer
			UE_LOGF(LogMutableCore, Error, "CopyMutableIndexBuffers is converting an empty mesh.");
			return false;
		}

		if (InMutableMesh->GetIndexBuffers().IsDescriptor())
		{
			UE_LOGF(LogMutableCore, Error, "CopyMutableIndexBuffers is converting a mesh descriptor.");
			return false;
		}

		const uint8* DataPtr = InMutableMesh->GetIndexBuffers().GetBufferData(0);
		const int32 ElementSize = InMutableMesh->GetIndexBuffers().GetElementSize(0);

		if (!LODResource.MultiSizeIndexContainer.IsIndexBufferValid())
		{
			LODResource.MultiSizeIndexContainer.CreateIndexBuffer(ElementSize);
		}

		// UE-363228: Add a collapsed triangle whenever instead of disabling missing sections
		const bool bAddCollapsedTriangle = LODResource.RenderSections.Num() != InMutableMesh->Surfaces.Num();

		// Don't assume the buffer is empty, otherwise we may add extra elements using Insert(). 
		{
			const int32 NumIndices = MutableIndexCount + 3 * (int32)bAddCollapsedTriangle;
			LODResource.MultiSizeIndexContainer.GetIndexBuffer()->Empty(NumIndices);
			LODResource.MultiSizeIndexContainer.GetIndexBuffer()->Insert(0, NumIndices);
		}

		// The mutable mesh sizes its indices from its own vertex count, so it may be narrower than the buffer it is
		// being copied into. The copy below converts the width instead of requiring both to match.
		const int32 DestElementSize = LODResource.MultiSizeIndexContainer.GetDataTypeSize();

		if (DestElementSize == ElementSize)
		{
			FMemory::Memcpy(LODResource.MultiSizeIndexContainer.GetIndexBuffer()->GetPointerTo(0), DataPtr, MutableIndexCount * ElementSize);
		}
		else if (ElementSize == static_cast<int32>(sizeof(uint16))
			&& DestElementSize == static_cast<int32>(sizeof(uint32)))
		{
			const uint16* Src = reinterpret_cast<const uint16*>(DataPtr);
			uint32* Dest = static_cast<uint32*>(LODResource.MultiSizeIndexContainer.GetIndexBuffer()->GetPointerTo(0));
			for (int32 Index = 0; Index < MutableIndexCount; ++Index)
			{
				Dest[Index] = Src[Index];
			}
		}
		else // Narrowing would silently corrupt the mesh. It must never be requested.
		{
			FMemory::Memzero(LODResource.MultiSizeIndexContainer.GetIndexBuffer()->GetPointerTo(0), (MutableIndexCount + 3 * bAddCollapsedTriangle) * DestElementSize);
			check(false);
			return false;
		}

		if (bAddCollapsedTriangle)
		{
			FMemory::Memzero(LODResource.MultiSizeIndexContainer.GetIndexBuffer()->GetPointerTo(MutableIndexCount), 3 * DestElementSize);
		}

		check(!RenderToMutableSectionIndexMap || RenderToMutableSectionIndexMap->Num() == LODResource.RenderSections.Num());
		for (int32 SectionIndex = 0; SectionIndex < LODResource.RenderSections.Num(); ++SectionIndex)
		{
			FSkelMeshRenderSection& Section = LODResource.RenderSections[SectionIndex];

			int32 MutableSectionIndex = SectionIndex;
			if (RenderToMutableSectionIndexMap)
			{
				MutableSectionIndex = (*RenderToMutableSectionIndexMap)[SectionIndex];
			}

			const FMeshSurface* Surface = nullptr;
			if (MutableSectionIndex != INDEX_NONE)
			{
				Surface = &InMutableMesh->Surfaces[MutableSectionIndex];
			}

			if (Surface)
			{
				const int32 NumVertices = Surface->SubMeshes.Last().VertexEnd - Surface->SubMeshes[0].VertexBegin;

				bOutMarkRenderStateDirty |= Section.NumVertices != NumVertices;
				Section.NumVertices = NumVertices;

				const int32 IndexBegin = Surface->SubMeshes[0].IndexBegin;
				const int32 IndexEnd = Surface->SubMeshes.Last().IndexEnd;

				check(IndexBegin <= IndexEnd);
				check(IndexEnd * DestElementSize <= LODResource.MultiSizeIndexContainer.GetIndexBuffer()->GetResourceDataSize())

					check((IndexEnd - IndexBegin) % 3 == 0);
				const int32 NumTriangles = (IndexEnd - IndexBegin) / 3;

				bOutMarkRenderStateDirty |= Section.NumTriangles != NumTriangles;
				Section.NumTriangles = NumTriangles;

				bOutMarkRenderStateDirty |= Section.BaseIndex != IndexBegin;
				Section.BaseIndex = IndexBegin;

				const int32 VertexBegin = Surface->SubMeshes[0].VertexBegin;

				bOutMarkRenderStateDirty |= Section.BaseVertexIndex != VertexBegin;
				Section.BaseVertexIndex = VertexBegin;
			}
			else
			{
				// Section.bDisabled = true; // UE-363228: Disabling sections after the mesh is generated produces visual artifacts.

				// Only report the section as modified if the values actually change. 
				bOutMarkRenderStateDirty |= Section.NumTriangles != 1
					|| Section.NumVertices != 0
					|| Section.BaseIndex != MutableIndexCount
					|| Section.BaseVertexIndex != 0;

				Section.NumTriangles = 1;
				Section.NumVertices = 0;
				Section.BaseIndex = MutableIndexCount;
				Section.BaseVertexIndex = 0;
			}
		}

		return true;
	}


	void CopyMutableSkinWeightProfilesBuffers(
		FSkeletalMeshLODRenderData& LODResource,
		USkeletalMesh& SkeletalMesh,
		int32 LODIndex,
		const FMesh* InMutableMesh)
	{
		MUTABLE_CPUPROFILER_SCOPE(CopyMutableSkinWeightProfilesBuffers);

		const uint8 NumInfluences = LODResource.GetVertexBufferMaxBoneInfluences();
		const bool b16BitBoneIndices = LODResource.SkinWeightVertexBuffer.Use16BitBoneIndex();
		const bool b16BitBoneWeights = LODResource.SkinWeightVertexBuffer.Use16BitBoneWeight();

		const int32 BoneIndexByteSize = LODResource.SkinWeightVertexBuffer.GetBoneIndexByteSize();
		const int32 BoneWeightByteSize = LODResource.SkinWeightVertexBuffer.GetBoneWeightByteSize();

		const uint8 BoneIndicesStride = NumInfluences * BoneIndexByteSize;
		const uint8 BoneWeightsStride = NumInfluences * BoneWeightByteSize;

		for (const FSkinWeightProfile& Profile : InMutableMesh->SkinWeightProfiles)
		{
			if (Profile.VertexIndexToInfluenceOffset.IsEmpty())
			{
				continue;
			}

			if (Profile.NumBoneInfluences == 0)
			{
				check(false);
				continue;
			}

			// Basic Buffer override settings
			FRuntimeSkinWeightProfileData& Override = LODResource.SkinWeightProfilesData.AddOverrideData(Profile.Name);
			Override.NumWeightsPerVertex = NumInfluences;

			// BoneIndices channel info
			const uint8 SourceBoneIndexByteSize = Profile.bUse16BitBoneIndex ? 2 : 1;
			const uint8 SourceBoneIndicesStride = SourceBoneIndexByteSize * Profile.NumBoneInfluences;

			// BoneWeights channel info
			const uint8 SourceBoneWeightByteSize = Profile.bUse16BitBoneWeight ? 2 : 1;
			const uint8 SourceBoneWeightsStride = SourceBoneWeightByteSize * Profile.NumBoneInfluences;

			check(b16BitBoneIndices == Profile.bUse16BitBoneIndex);
			check(b16BitBoneWeights == Profile.bUse16BitBoneWeight);
			check(NumInfluences >= Profile.NumBoneInfluences);

			const int32 NumBoneWeights = Profile.BoneIDs.Num() / SourceBoneIndicesStride;

			// Copy Bone IDs. May add padding if source data has less influences.
			if (BoneIndexByteSize == SourceBoneIndexByteSize)
			{
				if (NumInfluences == Profile.NumBoneInfluences)
				{
					Override.BoneIDs = Profile.BoneIDs;
				}
				else
				{
					Override.BoneIDs.SetNumZeroed(NumBoneWeights * BoneIndicesStride);

					uint8* BoneIDsData = Override.BoneIDs.GetData();
					const uint8* SourceBoneIDsData = Profile.BoneIDs.GetData();

					for (int32 WeightIndex = 0; WeightIndex < NumBoneWeights; ++WeightIndex)
					{
						FMemory::Memcpy(BoneIDsData, SourceBoneIDsData, SourceBoneIndicesStride);

						BoneIDsData += BoneIndicesStride;
						SourceBoneIDsData += SourceBoneIndicesStride;
					}
				}
			}
			else
			{
				Override.BoneIDs.SetNumZeroed(NumBoneWeights * BoneIndicesStride);

				uint16* TypedDestBoneIDsData = reinterpret_cast<uint16*>(Override.BoneIDs.GetData());
				const uint8* SourceBoneIDsData = Profile.BoneIDs.GetData();

				for (int32 WeightIndex = 0; WeightIndex < NumBoneWeights; ++WeightIndex)
				{
					for (int32 InfluenceIndex = 0; InfluenceIndex < Profile.NumBoneInfluences; ++InfluenceIndex)
					{
						*(TypedDestBoneIDsData + InfluenceIndex) = *(SourceBoneIDsData + InfluenceIndex);
					}

					TypedDestBoneIDsData += NumInfluences;
					SourceBoneIDsData += SourceBoneIndicesStride;
				}
			}

			// Copy Bone Weights. May add padding if source data has less influences.
			if (BoneWeightByteSize == SourceBoneWeightByteSize)
			{
				if (NumInfluences == Profile.NumBoneInfluences)
				{
					Override.BoneWeights = Profile.BoneWeights;
				}
				else
				{
					Override.BoneWeights.SetNumZeroed(NumBoneWeights * BoneWeightsStride);

					uint8* DestBoneWeights = Override.BoneWeights.GetData();
					const uint8* SourceBoneWeights = Profile.BoneWeights.GetData();

					for (int32 WeightIndex = 0; WeightIndex < NumBoneWeights; ++WeightIndex)
					{
						FMemory::Memzero(DestBoneWeights, BoneWeightsStride);
						FMemory::Memcpy(DestBoneWeights, SourceBoneWeights, SourceBoneWeightsStride);

						DestBoneWeights += BoneWeightsStride;
						SourceBoneWeights += SourceBoneWeightsStride;
					}
				}
			}
			else
			{
				Override.BoneWeights.SetNumZeroed(NumBoneWeights * BoneWeightsStride);

				uint16* TypedDestBoneWeights = reinterpret_cast<uint16*>(Override.BoneWeights.GetData());
				const uint8* SourceBoneWeights = Profile.BoneWeights.GetData();

				for (int32 SourceWeightIndex = 0; SourceWeightIndex < NumBoneWeights; ++SourceWeightIndex)
				{
					FMemory::Memzero(TypedDestBoneWeights, BoneWeightsStride);

					for (int32 InfluenceIndex = 0; InfluenceIndex < Profile.NumBoneInfluences; ++InfluenceIndex)
					{
						*(TypedDestBoneWeights + InfluenceIndex) = static_cast<uint16>(*(SourceBoneWeights + InfluenceIndex)) * 257;
					}

					TypedDestBoneWeights += NumInfluences;
					SourceBoneWeights += SourceBoneWeightsStride;
				}
			}

			// Add VertexIndex to Influence Offset 
			const int32 NumVertices = Profile.VertexIndexToInfluenceOffset.Num();
			Override.VertexIndexToInfluenceOffset.Reserve(NumVertices);

			for (const FSkinWeightProfile::FVertexInfo& VertexInfo : Profile.VertexIndexToInfluenceOffset)
			{
				Override.VertexIndexToInfluenceOffset.Add(VertexInfo.VertexIndex, VertexInfo.InfluenceOffset);
			}
		}

		LODResource.SkinWeightProfilesData.Init(&LODResource.SkinWeightVertexBuffer);
		SkeletalMesh.SetSkinWeightProfilesData(LODIndex, LODResource.SkinWeightProfilesData);
	}


	int32 CalculateMorphNumVertices(TConstArrayView<uint32> MorphHeadersDataView)
	{
		using namespace UE::MorphTargetVertexCodec;

		if (MorphHeadersDataView.Num() == 0)
		{
			return 0;
		}

		int32 NumBatches = MorphHeadersDataView.Num() / UE::MorphTargetVertexCodec::NumBatchHeaderDwords;

		int32 NumMorphVertices = 0;
		for (int32 BatchHeaderIndex = 0; BatchHeaderIndex < NumBatches; ++BatchHeaderIndex)
		{
			TConstArrayView<uint32> BatchHeaderData(
				MorphHeadersDataView.GetData() + BatchHeaderIndex * UE::MorphTargetVertexCodec::NumBatchHeaderDwords,
				UE::MorphTargetVertexCodec::NumBatchHeaderDwords);

			FDeltaBatchHeader BatchHeader;
			ReadHeader(BatchHeader, BatchHeaderData);

			NumMorphVertices += BatchHeader.NumElements;
		}

		return NumMorphVertices;
	}

#if !WITH_EDITOR
	void ReconstructMorphTargetsFromMeshCompressedData(const FMesh& Mesh, TArray<FMorphTargetCompressedLODModel>& OutMorphTargets, EMorphUsageFlags UsageFilter)
	{
		MUTABLE_CPUPROFILER_SCOPE(ReconstructMorphTargetsFromMeshCompressedData_ToCompressed);

		using namespace UE::MorphTargetVertexCodec;

		const int32 NumMorphs = Mesh.Morph.Names.Num();
		OutMorphTargets.SetNum(NumMorphs);

		for (int32 MorphIndex = 0; MorphIndex < NumMorphs; ++MorphIndex)
		{
			if (EnumHasAnyFlags(Mesh.Morph.UsageFlagsPerMorph[MorphIndex], UsageFilter))
			{
				const float PositionPrecision = Mesh.Morph.PositionPrecision;
				const float TangentZPrecision = Mesh.Morph.TangentZPrecision;

				OutMorphTargets[MorphIndex].PositionPrecision = PositionPrecision;
				OutMorphTargets[MorphIndex].TangentPrecision = TangentZPrecision;

				const uint32 BatchStartOffset = Mesh.Morph.BatchStartOffsetPerMorph[MorphIndex];
				const uint32 MorphNumBatches = Mesh.Morph.BatchesPerMorph[MorphIndex];

				OutMorphTargets[MorphIndex].PackedDeltaHeaders.SetNumUninitialized(MorphNumBatches);

				int32 MorphDeltaDataBeginInDwords = 0;
				int32 MorphDeltaDataEndInDwords = 0;

				if (MorphNumBatches > 0)
				{
					// Get the Offset value for the morph target first batch.
					MorphDeltaDataBeginInDwords = Mesh.MorphDataBuffer[BatchStartOffset * NumBatchHeaderDwords] / sizeof(uint32);

					for (uint32 BatchHeaderIndex = 0; BatchHeaderIndex < MorphNumBatches; ++BatchHeaderIndex)
					{
						TConstArrayView<uint32> BatchHeaderData(
							&Mesh.MorphDataBuffer[(BatchStartOffset + BatchHeaderIndex) * NumBatchHeaderDwords],
							NumBatchHeaderDwords);

						FDeltaBatchHeader& Header = OutMorphTargets[MorphIndex].PackedDeltaHeaders[BatchHeaderIndex];
						ReadHeader(Header, BatchHeaderData);
					}

					MorphDeltaDataEndInDwords =
						OutMorphTargets[MorphIndex].PackedDeltaHeaders.Last().DataOffset / sizeof(uint32) +
						CalculateBatchDwords(OutMorphTargets[MorphIndex].PackedDeltaHeaders.Last());

					// Fixup header offset.
					for (uint32 BatchHeaderIndex = 0; BatchHeaderIndex < MorphNumBatches; ++BatchHeaderIndex)
					{
						FDeltaBatchHeader& Header = OutMorphTargets[MorphIndex].PackedDeltaHeaders[BatchHeaderIndex];
						Header.DataOffset -= MorphDeltaDataBeginInDwords * sizeof(uint32);
					}
				}

				OutMorphTargets[MorphIndex].PackedDeltaData.SetNumUninitialized(MorphDeltaDataEndInDwords - MorphDeltaDataBeginInDwords);
				FMemory::Memcpy(
					OutMorphTargets[MorphIndex].PackedDeltaData.GetData(),
					Mesh.MorphDataBuffer.GetData() + MorphDeltaDataBeginInDwords,
					(MorphDeltaDataEndInDwords - MorphDeltaDataBeginInDwords) * sizeof(uint32));
			}
		}
	}
#endif

	void ReconstructMorphTargetsFromMeshCompressedData(const FMesh& Mesh, TArray<FMorphTargetLODModel>& OutMorphTargets, EMorphUsageFlags UsageFilter)
	{
		MUTABLE_CPUPROFILER_SCOPE(ReconstructMorphTargetsFromMeshCompressedData_ToUncompressed);

		using namespace UE::MorphTargetVertexCodec;

		const int32 NumMorphs = Mesh.Morph.Names.Num();
		OutMorphTargets.SetNum(NumMorphs);

		for (int32 MorphIndex = 0; MorphIndex < NumMorphs; ++MorphIndex)
		{
			if (EnumHasAnyFlags(Mesh.Morph.UsageFlagsPerMorph[MorphIndex], UsageFilter))
			{
				OutMorphTargets[MorphIndex].SectionIndices = Mesh.Morph.SurfacesInUsePerMorph[MorphIndex];

				const float PositionPrecision = Mesh.Morph.PositionPrecision;
				const float TangentZPrecision = Mesh.Morph.TangentZPrecision;

				const int32 BatchStartOffset = Mesh.Morph.BatchStartOffsetPerMorph[MorphIndex];
				const int32 MorphNumBatches = Mesh.Morph.BatchesPerMorph[MorphIndex];

				check((BatchStartOffset + MorphNumBatches) * NumBatchHeaderDwords <= (uint32)Mesh.MorphDataBuffer.Num());
				TConstArrayView<uint32> MorphHeadersView = TConstArrayView<uint32>(
					Mesh.MorphDataBuffer.GetData() + BatchStartOffset * NumBatchHeaderDwords,
					MorphNumBatches * NumBatchHeaderDwords);

				int32 NumMorphVertices = CalculateMorphNumVertices(MorphHeadersView);

				OutMorphTargets[MorphIndex].Vertices.SetNumUninitialized(NumMorphVertices);
				OutMorphTargets[MorphIndex].NumVertices = NumMorphVertices;

				TConstArrayView<uint32> MorphDataBufferView = Mesh.MorphDataBuffer;

				int32 MorphVertexIndex = 0;
				for (int32 BatchHeaderIndex = 0; BatchHeaderIndex < MorphNumBatches; ++BatchHeaderIndex)
				{
					check((BatchStartOffset + BatchHeaderIndex) * NumBatchHeaderDwords + NumBatchHeaderDwords <= (uint32)MorphDataBufferView.Num());
					TConstArrayView<uint32> BatchHeaderData(
						MorphDataBufferView.GetData() + (BatchStartOffset + BatchHeaderIndex) * NumBatchHeaderDwords,
						NumBatchHeaderDwords);

					FDeltaBatchHeader BatchHeader;
					ReadHeader(BatchHeader, BatchHeaderData);

					if (BatchHeader.NumElements == 0)
					{
						continue;
					}

					TArray<FQuantizedDelta, TInlineAllocator<UE::MorphTargetVertexCodec::BatchSize>> QuantizedDeltas;
					QuantizedDeltas.SetNumUninitialized(BatchHeader.NumElements);

					const uint32 BatchSizeInDwords = CalculateBatchDwords(BatchHeader);

					check(BatchHeader.DataOffset / sizeof(uint32) + BatchSizeInDwords <= (uint32)MorphDataBufferView.Num());
					TConstArrayView<uint32> Data(
						MorphDataBufferView.GetData() + (BatchHeader.DataOffset / sizeof(uint32)),
						BatchSizeInDwords);

					ReadQuantizedDeltas(QuantizedDeltas, BatchHeader, Data);
					for (FQuantizedDelta& QuantizedDelta : QuantizedDeltas)
					{
						FMorphTargetDelta& Delta = OutMorphTargets[MorphIndex].Vertices[MorphVertexIndex++];
						DequantizeDelta(Delta, BatchHeader.bTangents, QuantizedDelta, Mesh.Morph.PositionPrecision, Mesh.Morph.TangentZPrecision);
					}
				}

				check(MorphVertexIndex == NumMorphVertices);
			}
		}
	}


	void ClothVertexBuffers(
		FSkeletalMeshLODRenderData& LODResource,
		const UE::Mutable::Private::FMesh& MutableMesh,
		TOptional<TConstArrayView<int32>> RenderToMutableSectionIndexMap)
	{
		const int32 NumSections = MutableMesh.ClothSections.Num();
		check(MutableMesh.Surfaces.Num() == MutableMesh.ClothSections.Num());

		int32 DataSize = 0;
		for (int32 SectionIndex = 0; SectionIndex < NumSections; ++SectionIndex)
		{
			DataSize += MutableMesh.ClothSections[SectionIndex].Data.Num();
		}

		TArray<FMeshToMeshVertData> Data;
		Data.Reserve(DataSize);

		const int32 NumRenderSections = LODResource.RenderSections.Num();

		TArray<FClothBufferIndexMapping> Mappings;
		Mappings.SetNumZeroed(NumRenderSections);

		check(!RenderToMutableSectionIndexMap || RenderToMutableSectionIndexMap->Num() == NumRenderSections);
		for (int32 SectionIndex = 0; SectionIndex < NumRenderSections; ++SectionIndex)
		{
			int32 MutableSectionIndex = SectionIndex;
			if (RenderToMutableSectionIndexMap)
			{
				MutableSectionIndex = (*RenderToMutableSectionIndexMap)[SectionIndex];
			}

			FSkelMeshRenderSection& RenderSection = LODResource.RenderSections[SectionIndex];

			// If MutableSectionIndex is INDEX_NONE, the section has been removed from this LOD entirely and CopyMutableIndexBuffers left a 0-vertex placeholder.
			const UE::Mutable::Private::FCloth* Cloth = MutableSectionIndex != INDEX_NONE ? &MutableMesh.ClothSections[MutableSectionIndex] : nullptr;
			const int32 NumClothVertices = Cloth ? Cloth->Data.Num() : 0;

			if (Cloth && Cloth->IsValid() && NumClothVertices)
			{
				FClothBufferIndexMapping& Mapping = Mappings[SectionIndex];
				Mapping.BaseVertexIndex = RenderSection.BaseVertexIndex;
				Mapping.MappingOffset = static_cast<uint32>(Data.Num());
				Mapping.LODBiasStride = NumClothVertices;

				Data.Append(Cloth->Data);

				// Cloth hack. This data should not be used.
				RenderSection.ClothMappingDataLODs.SetNum(1, EAllowShrinking::No);
				RenderSection.ClothMappingDataLODs[0].SetNum(NumClothVertices, EAllowShrinking::No);
				FMemory::Memcpy(&RenderSection.ClothMappingDataLODs[0][0], Cloth->Data.GetData(), NumClothVertices * sizeof(FMeshToMeshVertData));
			}
			else
			{
				// A section without cloth must not keep the (dummy) clothing data. The vertex factory setup computes the number
				// of cloth influences per vertex from it, which for a removed section's 0-vertex placeholder would divide by zero.
				// The Mapping is already zeroed by the initialization.
				RenderSection.ClothMappingDataLODs.Reset();
			}
		}

		if (!Data.IsEmpty() || LODResource.ClothVertexBuffer.GetNumVertices() > 0)
		{
			LODResource.ClothVertexBuffer.Init(Data, Mappings);
		}
	}


	void UpdateSkeletalMeshLODRenderDataBuffersSize(FSkeletalMeshLODRenderData& LODResource)
	{
		LODResource.BuffersSize = 0;

		// Add VertexBuffers' size
		LODResource.BuffersSize += LODResource.StaticVertexBuffers.PositionVertexBuffer.GetAllocatedSize();
		LODResource.BuffersSize += LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.GetResourceSize();
		LODResource.BuffersSize += LODResource.StaticVertexBuffers.ColorVertexBuffer.GetAllocatedSize();
		LODResource.BuffersSize += LODResource.SkinWeightVertexBuffer.GetVertexDataSize();

		// Add Optional VertexBuffers' size
		LODResource.BuffersSize += LODResource.ClothVertexBuffer.GetVertexDataSize();
		LODResource.BuffersSize += LODResource.SkinWeightProfilesData.GetResourcesSize();
		LODResource.BuffersSize += LODResource.MorphTargetVertexInfoBuffers.GetMorphDataSizeInBytes();

		// Add IndexBuffer's size
		if (LODResource.MultiSizeIndexContainer.IsIndexBufferValid())
		{
			LODResource.BuffersSize += LODResource.MultiSizeIndexContainer.GetIndexBuffer()->GetResourceDataSize();
		}

		// Add HalfEdgeBuffer's size, one entry per vertex and per index. Descriptor LODs build it when they are streamed in. Like
		// the vertex buffers, their size comes from the descriptor counts, which are an upper bound if the mesh is clipped.
		if (ShouldBuildHalfEdgeBuffer(Algo::AnyOf(LODResource.RenderSections, &FSkelMeshRenderSection::bRecomputeTangent)))
		{
			const uint32 NumIndices = LODResource.MultiSizeIndexContainer.IsIndexBufferValid() ? LODResource.MultiSizeIndexContainer.GetIndexBuffer()->Num() : 0;
			LODResource.BuffersSize += (LODResource.StaticVertexBuffers.PositionVertexBuffer.GetNumVertices() + NumIndices) * sizeof(int32);
		}
	}


	struct FCopyUnit
	{
		const uint8* Source = nullptr;
		uint8* Dest = nullptr;
		uint32 DataSize = 0;
	};

	struct FSourceMeshBuffers
	{
		TArray<const FMeshBuffer*> Buffers;
	};

	struct FSkeletalMeshConversionInfo
	{
		bool bIsDescriptor = false;

		int32 NumSurfaces = 0;

		int32 NumVertices = 0;

		int32 NumIndices = 0;
		int32 IndexSize = 0;

		TArray<int32> NumVerticesPerMesh;
		TArray<int32> NumIndicesPerMesh;

		TArray<int32> VertexOffsetPerMesh;
		TArray<int32> IndexOffsetPerMesh;

		int32 NumTexCoords = 0;
		bool bUseFullPrecisionUVs = false;
		bool bUseHighPrecisionTangentBasis = false;

		uint16 NumBoneInfluences = 0;
		TArray<uint8> NumBoneInfluencesPerMesh;
		bool bUse16BitBoneWeight = false;
		bool bUse16BitBoneIndex = false;

		bool bHasVertexColors = false;

		TArray<FSourceMeshBuffers> SourceBuffersByType;

		TArray<FName> MorphNames;

		// Cloth
		int32 NumMeshToMeshVertexData = 0;

		struct FSourceMorphInfo
		{
			uint8 MeshIndex = 0;
			uint8 SurfaceIndex = 0;
			uint16 MorphIndex = 0;
		};

		TArray<TArray<FSourceMorphInfo>, TInlineAllocator<128>> MorphNameToMorphData;
	};

	FSkeletalMeshConversionInfo GatherCommonBuffersInfo(const TArray<TManagedPtr<const FMesh>>& Meshes)
	{
		FSkeletalMeshConversionInfo Result;

		const int32 NumMeshes = Meshes.Num();
		Result.NumVerticesPerMesh.SetNum(NumMeshes);
		Result.NumIndicesPerMesh.SetNum(NumMeshes);

		Result.VertexOffsetPerMesh.SetNum(NumMeshes);
		Result.IndexOffsetPerMesh.SetNum(NumMeshes);
		Result.NumBoneInfluencesPerMesh.SetNum(NumMeshes);

		Result.SourceBuffersByType.SetNum(EBaseMeshBufferType::NumTypes);

		for (FSourceMeshBuffers& SourceBuffer : Result.SourceBuffersByType)
		{
			SourceBuffer.Buffers.Init(nullptr, NumMeshes);
		}

		for (int32 MeshIndex = 0; MeshIndex < NumMeshes; ++MeshIndex)
		{
			const TManagedPtr<const FMesh>& Mesh = Meshes[MeshIndex];
			if (!Mesh)
			{
				continue;
			}

			if (!Mesh->GetVertexCount() || !Mesh->GetIndexCount())
			{
				continue;
			}

			check(Mesh->GetSurfaceCount() == 1);
			Result.NumSurfaces += Mesh->GetSurfaceCount();

			Result.VertexOffsetPerMesh[MeshIndex] = Result.NumVertices;
			Result.NumVertices += Mesh->GetVertexCount();

			Result.IndexOffsetPerMesh[MeshIndex] = Result.NumIndices;
			Result.NumIndices += Mesh->GetIndexCount();
			Result.IndexSize = FMath::Max(Result.IndexSize, (int32)Mesh->GetIndexBuffers().Buffers[0].ElementSize);

			Result.NumVerticesPerMesh[MeshIndex] = Mesh->GetVertexCount();
			Result.NumIndicesPerMesh[MeshIndex] = Mesh->GetIndexCount();

			const FMeshBufferSet& VertexBuffers = Mesh->GetVertexBuffers();
			Result.bIsDescriptor = Result.bIsDescriptor || VertexBuffers.IsDescriptor();

			// Fill VertexBuffers info
			for (const FMeshBuffer& Buffer : VertexBuffers.Buffers)
			{
				EBaseMeshBufferType BufferType = EBaseMeshBufferType::None;

				const int32 NumChannels = Buffer.Channels.Num();
				for (int32 ChannelIndex = 0; ChannelIndex < NumChannels; ++ChannelIndex)
				{
					const FMeshBufferChannel& Channel = Buffer.Channels[ChannelIndex];
					switch (Channel.Semantic)
					{
					case EMeshBufferSemantic::Position:
					{
						BufferType = EBaseMeshBufferType::Position;
						break;
					}
					case EMeshBufferSemantic::TexCoords:
					{
						BufferType = EBaseMeshBufferType::TexCoords;
						Result.NumTexCoords = FMath::Max(Result.NumTexCoords, NumChannels);
						Result.bUseFullPrecisionUVs = Result.bUseFullPrecisionUVs || Channel.Format == EMeshBufferFormat::Float32;

						ChannelIndex = NumChannels; // No need to iterate the rest of the channels
						break;
					}
					case EMeshBufferSemantic::Tangent:
					{
						BufferType = EBaseMeshBufferType::Tangent;
						Result.bUseHighPrecisionTangentBasis = Result.bUseHighPrecisionTangentBasis || Channel.Format != EMeshBufferFormat::PackedDirS8;
						ChannelIndex = NumChannels; // No need to iterate the rest of the channels
						break;
					}
					case EMeshBufferSemantic::BoneIndices:
					{
						BufferType = EBaseMeshBufferType::Skinning;
						Result.NumBoneInfluences = FMath::Max(Result.NumBoneInfluences, Channel.ComponentCount);
						Result.NumBoneInfluencesPerMesh[MeshIndex] = Channel.ComponentCount;
						Result.bUse16BitBoneIndex = Result.bUse16BitBoneIndex || Channel.Format == EMeshBufferFormat::UInt16;
						break;
					}
					case EMeshBufferSemantic::BoneWeights:
					{
						BufferType = EBaseMeshBufferType::Skinning;
						Result.bUse16BitBoneWeight = Result.bUse16BitBoneWeight || Channel.Format == EMeshBufferFormat::NUInt16;
						break;
					}
					case EMeshBufferSemantic::Color:
					{
						BufferType = EBaseMeshBufferType::Color;
						Result.bHasVertexColors = true;
						break;
					}
					default:
						break;
					}
				}

				if (BufferType != EBaseMeshBufferType::None)
				{
					check(Result.SourceBuffersByType.IsValidIndex(BufferType));
					check(Result.SourceBuffersByType[BufferType].Buffers.IsValidIndex(MeshIndex));
					Result.SourceBuffersByType[BufferType].Buffers[MeshIndex] = &Buffer;
				}
			}

			// Fill IndexBuffer Info
			check(Result.SourceBuffersByType.IsValidIndex(EBaseMeshBufferType::Indices));
			check(Result.SourceBuffersByType[EBaseMeshBufferType::Indices].Buffers.IsValidIndex(MeshIndex));
			Result.SourceBuffersByType[EBaseMeshBufferType::Indices].Buffers[MeshIndex] = &Mesh->GetIndexBuffers().Buffers[0];

			const int32 NumMorphs = Mesh->Morph.Names.Num();
			for (int32 MorphIndex = 0; MorphIndex < NumMorphs; ++MorphIndex)
			{
				const int32 MorphNameIndex = Result.MorphNames.AddUnique(Mesh->Morph.Names[MorphIndex]);
				if (!Result.MorphNameToMorphData.IsValidIndex(MorphNameIndex))
				{
					Result.MorphNameToMorphData.AddDefaulted();
				}

				FSkeletalMeshConversionInfo::FSourceMorphInfo& MorphInfo = Result.MorphNameToMorphData[MorphNameIndex].AddDefaulted_GetRef();
				MorphInfo.MeshIndex = MeshIndex;
				MorphInfo.SurfaceIndex = Result.NumSurfaces - 1;
				MorphInfo.MorphIndex = MorphIndex;
			}

			if (Mesh->ClothSections.IsValidIndex(0))
			{
				check(Mesh->ClothSections.Num() == 1);
				Result.NumMeshToMeshVertexData += Mesh->ClothSections[0].Data.Num();
			}

		}

		if (Result.NumVertices > MAX_uint16)
		{
			Result.IndexSize = 4;
		}

		return Result;
	}


	void CopyIndices(uint8* DestData, EMeshBufferFormat DestFormat, const uint8* SourceData, const EMeshBufferFormat SourceFormat, const int32 BaseVertex, const int32 NumSourceIndices)
	{
		if (!DestData || !SourceData)
		{
			check(false);
			return;
		}

		switch (DestFormat)
		{
		case EMeshBufferFormat::UInt16:
		{
			check(SourceFormat == EMeshBufferFormat::UInt16);

			uint16* TypedDestData = reinterpret_cast<uint16*>(DestData);
			const uint16* TypedSourceData = reinterpret_cast<const uint16*>(SourceData);

			for (int32 Index = 0; Index < NumSourceIndices; ++Index)
			{
				*TypedDestData = *TypedSourceData + static_cast<uint16>(BaseVertex);
				++TypedDestData;
				++TypedSourceData;
			}

			break;
		}
		case EMeshBufferFormat::UInt32:
		{
			uint32* TypedDestData = reinterpret_cast<uint32*>(DestData);

			if (SourceFormat == EMeshBufferFormat::UInt32)
			{
				const uint32* TypedSourceData = reinterpret_cast<const uint32*>(SourceData);

				for (int32 Index = 0; Index < NumSourceIndices; ++Index)
				{
					*TypedDestData = BaseVertex + *TypedSourceData;
					++TypedDestData;
					++TypedSourceData;
				}
			}
			else if (SourceFormat == EMeshBufferFormat::UInt16)
			{
				const uint16* TypedSourceData = reinterpret_cast<const uint16*>(SourceData);

				for (int32 Index = 0; Index < NumSourceIndices; ++Index)
				{
					*TypedDestData = BaseVertex + *TypedSourceData;
					++TypedDestData;
					++TypedSourceData;
				}
			}
			else
			{
				unimplemented();
			}
			break;
		}
		default: unimplemented();
			break;
		}
	}

	void CopyTexCoords(uint8* DestData, EMeshBufferFormat DestFormat, const uint8* SourceData, const EMeshBufferFormat SourceFormat, const uint8 NumTexCoords, const uint8 NumTexCoordsSource, const int32 NumVerticesSource)
	{
		if (!DestData || !SourceData)
		{
			check(false);
			return;
		}

		check(NumTexCoords <= MAX_TEXCOORDS);

		const uint32 DestDataStride = NumTexCoords * 2 * GetMeshFormatData(DestFormat).SizeInBytes;
		const uint32 SourceDataStride = NumTexCoordsSource * 2 * GetMeshFormatData(SourceFormat).SizeInBytes;

		if (DestFormat == SourceFormat)
		{
			if (NumTexCoords == NumTexCoordsSource)
			{
				FMemory::Memcpy(DestData, SourceData, NumVerticesSource * SourceDataStride);
			}
			else
			{
				for (int32 LocalVertexIndex = 0; LocalVertexIndex < NumVerticesSource; ++LocalVertexIndex)
				{
					FMemory::Memzero(DestData, DestDataStride);
					FMemory::Memcpy(DestData, SourceData, SourceDataStride);
					DestData += DestDataStride;
					SourceData += SourceDataStride;
				}
			}
		}
		else if (DestFormat == EMeshBufferFormat::Float32 &&
			SourceFormat == EMeshBufferFormat::Float16)
		{
			const FFloat16* TypedSourceData = reinterpret_cast<const FFloat16*>(SourceData);

			float AuxDestData[MAX_TEXCOORDS * 2] = {};

			for (int32 LocalVertexIndex = 0; LocalVertexIndex < NumVerticesSource; ++LocalVertexIndex)
			{
				for (int32 TexCoordIndex = 0; TexCoordIndex < NumTexCoordsSource; ++TexCoordIndex)
				{
					AuxDestData[TexCoordIndex * 2] = TypedSourceData[TexCoordIndex * 2];
					AuxDestData[TexCoordIndex * 2 + 1] = TypedSourceData[TexCoordIndex * 2 + 1];
				}

				FMemory::Memcpy(DestData, AuxDestData, DestDataStride);

				DestData += DestDataStride;
				TypedSourceData += NumTexCoordsSource * 2;
			}
		}
		else
		{
			unimplemented(); // Target format is smaller than source format? This should never happen.
		}
	}

	void CopySkinWeights(uint8* DestData, const uint8 NumBoneInfluences, const EMeshBufferFormat BoneIndexFormat, const EMeshBufferFormat BoneWeightFormat,
		const uint8* SourceData, const uint8 NumBoneInfluencesSource, const EMeshBufferFormat BoneIndexFormatSource, const EMeshBufferFormat BoneWeightFormatSource,
		const int32 NumVerticesSource)
	{
		if (!DestData || !SourceData)
		{
			check(false);
			return;
		}

		const uint32 BoneIndexSize = GetMeshFormatData(BoneIndexFormat).SizeInBytes;
		const uint32 BoneWeightSize = GetMeshFormatData(BoneWeightFormat).SizeInBytes;
		const uint32 DestDataStride = NumBoneInfluences * (BoneIndexSize + BoneWeightSize);

		const uint32 BoneIndexSizeSource = GetMeshFormatData(BoneIndexFormatSource).SizeInBytes;
		const uint32 BoneWeightSizeSource = GetMeshFormatData(BoneWeightFormatSource).SizeInBytes;
		const uint32 SourceDataStride = NumBoneInfluencesSource * (BoneIndexSizeSource + BoneWeightSizeSource);

		const uint32 BoneIndicesStride = BoneIndexSize * NumBoneInfluences;
		const uint32 BoneWeightsStride = BoneWeightSize * NumBoneInfluences;

		const uint32 BoneIndicesSourceStride = BoneIndexSizeSource * NumBoneInfluencesSource;
		const uint32 BoneWeightsSourceStride = BoneWeightSizeSource * NumBoneInfluencesSource;

		if (BoneIndexSize == BoneIndexSizeSource &&
			BoneWeightSize == BoneWeightSizeSource)
		{
			if (NumBoneInfluences == NumBoneInfluencesSource)
			{
				FMemory::Memcpy(DestData, SourceData, NumVerticesSource * DestDataStride);
			}
			else
			{
				for (int32 VertexIndex = 0; VertexIndex < NumVerticesSource; ++VertexIndex)
				{
					FMemory::Memzero(DestData, DestDataStride);
					FMemory::Memcpy(DestData, SourceData, BoneIndicesSourceStride);
					FMemory::Memcpy(DestData + BoneIndicesStride, SourceData + BoneIndicesSourceStride, BoneWeightsSourceStride);

					DestData += DestDataStride;
					SourceData += SourceDataStride;
				}
			}
		}
		else
		{
			for (int32 VertexIndex = 0; VertexIndex < NumVerticesSource; ++VertexIndex)
			{
				FMemory::Memzero(DestData, DestDataStride);

				if (BoneIndexSize == BoneIndexSizeSource)
				{
					// Copy Indices
					FMemory::Memcpy(DestData, SourceData, BoneIndicesSourceStride);
				}
				else
				{
					// Convert Indices to new format
					for (int32 BoneIndex = 0; BoneIndex < NumBoneInfluencesSource; ++BoneIndex)
					{
						*(((uint16*)DestData) + BoneIndex) = *(SourceData + BoneIndex);
					}
				}

				DestData += BoneIndicesStride;
				SourceData += BoneIndicesSourceStride;

				// Copy Weights
				if (BoneWeightSize == BoneWeightSizeSource)
				{
					FMemory::Memcpy(DestData, SourceData, BoneWeightsSourceStride);
				}
				else
				{
					// Convert Weights to new format
					for (int32 BoneIndex = 0; BoneIndex < NumBoneInfluencesSource; ++BoneIndex)
					{
						*(((uint16*)DestData) + BoneIndex) = (*(SourceData + BoneIndex) * 257);
					}
				}

				DestData += BoneWeightsStride;
				SourceData += BoneWeightsSourceStride;
			}
		}
	}
	
	void MergeLODMeshesForConversion(FMesh* Result, TArray<TManagedPtr<const FMesh>>& Meshes)
	{
		FSkeletalMeshConversionInfo SkeletalMeshConversionInfo = GatherCommonBuffersInfo(Meshes);

		const int32 NumMeshes = Meshes.Num();

		FMeshBufferSet& ResultVertexBuffers = Result->GetVertexBuffers();
		FMeshBufferSet& ResultIndexBuffers = Result->GetIndexBuffers();

		if (SkeletalMeshConversionInfo.bIsDescriptor)
		{
			EnumAddFlags(Result->VertexBuffers.Flags, EMeshBufferSetFlags::IsDescriptor);
			EnumAddFlags(Result->IndexBuffers.Flags, EMeshBufferSetFlags::IsDescriptor);
		}

		{
			MUTABLE_CPUPROFILER_SCOPE(MergeLODMeshes_SetUpBuffers);

			ResultIndexBuffers.SetElementCount(SkeletalMeshConversionInfo.NumIndices);

			const int32 NumVertexBuffers = SkeletalMeshConversionInfo.bHasVertexColors ? 5 : 4;
			ResultVertexBuffers.SetBufferCount(NumVertexBuffers);
			ResultVertexBuffers.SetElementCount(SkeletalMeshConversionInfo.NumVertices);

			// Indices
			EMeshBufferFormat IndexBufferFormat = SkeletalMeshConversionInfo.IndexSize == 4 ? EMeshBufferFormat::UInt32 : EMeshBufferFormat::UInt16;
			MeshBufferUtils::SetupIndexBuffer(ResultIndexBuffers, IndexBufferFormat);

			// Position buffers
			MeshBufferUtils::SetupVertexPositionsBuffer(0, ResultVertexBuffers);

			// Tangent buffer
			MeshBufferUtils::SetupTangentBuffer(1, ResultVertexBuffers);

			// Texture coords buffer
			MeshBufferUtils::SetupTexCoordinatesBuffer(2, SkeletalMeshConversionInfo.NumTexCoords, SkeletalMeshConversionInfo.bUseFullPrecisionUVs, ResultVertexBuffers);

			// Skin buffer
			int32 BoneIndexSize = SkeletalMeshConversionInfo.bUse16BitBoneIndex ? sizeof(uint16) : sizeof(uint8);
			int32 BoneWeightSize = SkeletalMeshConversionInfo.bUse16BitBoneWeight ? sizeof(uint16) : sizeof(uint8);
			MeshBufferUtils::SetupSkinBuffer(3, BoneIndexSize, BoneWeightSize, SkeletalMeshConversionInfo.NumBoneInfluences, ResultVertexBuffers);

			// Color buffer
			if (SkeletalMeshConversionInfo.bHasVertexColors)
			{
				MeshBufferUtils::SetupVertexColorBuffer(4, ResultVertexBuffers);
			}
		}

		// Base buffers merge
		if (!SkeletalMeshConversionInfo.bIsDescriptor)
		{
			TArray<EBaseMeshBufferType> BufferTypesToConvert;
			BufferTypesToConvert.Reserve(EBaseMeshBufferType::NumTypes);

			// ParallelFor may execute the first buffer sync. Process Skin Weights since they are slower to convert to avoid over subscription
			BufferTypesToConvert.Add(EBaseMeshBufferType::Skinning);

			BufferTypesToConvert.Add(EBaseMeshBufferType::Position);
			BufferTypesToConvert.Add(EBaseMeshBufferType::Tangent);
			BufferTypesToConvert.Add(EBaseMeshBufferType::TexCoords);

			if (SkeletalMeshConversionInfo.bHasVertexColors)
			{
				BufferTypesToConvert.Add(EBaseMeshBufferType::Color);
			}

			BufferTypesToConvert.Add(EBaseMeshBufferType::Indices);

			ParallelExecutionUtils::InvokeBatchParallelForUnbalanced(BufferTypesToConvert.Num(), [
				BufferTypes = TArrayView<EBaseMeshBufferType>(BufferTypesToConvert),
				&SkeletalMeshConversionInfo,
				Result](int32 BufferTypeIndex)
				{
					EBaseMeshBufferType BufferType = BufferTypes[BufferTypeIndex];

					const TArray<const FMeshBuffer*>& SourceBuffers = SkeletalMeshConversionInfo.SourceBuffersByType[BufferType].Buffers;
					const int32 NumSourceBuffers = SourceBuffers.Num();

					check(SkeletalMeshConversionInfo.NumVerticesPerMesh.Num() == NumSourceBuffers);
					check(SkeletalMeshConversionInfo.NumIndicesPerMesh.Num() == NumSourceBuffers);

					if (BufferType == EBaseMeshBufferType::Indices)
					{
						MUTABLE_CPUPROFILER_SCOPE(MergeLODMeshes_Indices);

						FMeshBuffer& ResultIndexBuffer = Result->GetIndexBuffers().Buffers[0];
						const EMeshBufferFormat ResultFormat = ResultIndexBuffer.Channels[0].Format;
						const uint32 ResultDataStride = ResultIndexBuffer.ElementSize;

						uint32 BaseIndex = 0;
						for (int32 BufferIndex = 0; BufferIndex < NumSourceBuffers; ++BufferIndex)
						{
							const FMeshBuffer* SourceBuffer = SourceBuffers[BufferIndex];
							if (!SourceBuffer)
							{
								continue;
							}

							EMeshBufferFormat SourceFormat = SourceBuffer->Channels[0].Format;

							const int32 NumIndicesSource = SkeletalMeshConversionInfo.NumIndicesPerMesh[BufferIndex];
							const uint32 BaseVertex = SkeletalMeshConversionInfo.VertexOffsetPerMesh[BufferIndex];

							uint8* ResultData = ResultIndexBuffer.Data.GetData() + BaseIndex * ResultDataStride;

							CopyIndices(
								ResultData, ResultFormat,
								SourceBuffer->Data.GetData(), SourceFormat,
								BaseVertex,
								NumIndicesSource);

							BaseIndex += NumIndicesSource;
						}

						return;
					}


					FMeshBufferSet& ResultVertexBuffers = Result->GetVertexBuffers();
					const uint32 ResultNumVertices = ResultVertexBuffers.GetElementCount();

					int32 VertexIndex = 0;
					for (int32 BufferIndex = 0; BufferIndex < NumSourceBuffers; ++BufferIndex)
					{
						const FMeshBuffer* SourceBuffer = SourceBuffers[BufferIndex];
						const int32 NumVerticesSource = SkeletalMeshConversionInfo.NumVerticesPerMesh[BufferIndex];

						switch (BufferType)
						{
						case EBaseMeshBufferType::Position:
						{
							MUTABLE_CPUPROFILER_SCOPE(MergeLODMeshes_Position);

							uint8* PositionData = reinterpret_cast<uint8*>(ResultVertexBuffers.GetBufferData(0));
							const uint32 ResultDataStride = ResultVertexBuffers.GetElementSize(0);

							PositionData += VertexIndex * ResultDataStride;

							if (SourceBuffer)
							{
								check((VertexIndex + NumVerticesSource) * SourceBuffer->ElementSize <= ResultNumVertices * ResultDataStride);
								check(SourceBuffer->ElementSize == ResultDataStride);

								FMemory::Memcpy(PositionData, SourceBuffer->Data.GetData(), NumVerticesSource * ResultDataStride);
							}
							else if (NumVerticesSource > 0) // Mesh without Positions?
							{
								FMemory::Memzero(PositionData, NumVerticesSource * ResultDataStride);
								check(false);
							}

							break;
						}
						case EBaseMeshBufferType::TexCoords:
						{
							MUTABLE_CPUPROFILER_SCOPE(MergeLODMeshes_TexCoords);

							const uint32 TexCoordStride = ResultVertexBuffers.GetElementSize(2);

							uint8* TexCoordData = reinterpret_cast<uint8*>(ResultVertexBuffers.GetBufferData(2));
							TexCoordData += VertexIndex * TexCoordStride;

							if (SourceBuffer)
							{
								const int32 NumTexCoords = SkeletalMeshConversionInfo.NumTexCoords;
								EMeshBufferFormat TexCoordsFormat = SkeletalMeshConversionInfo.bUseFullPrecisionUVs ? EMeshBufferFormat::Float32 : EMeshBufferFormat::Float16;

								const uint8* SourceData = SourceBuffer->Data.GetData();
								const int32 NumTexCoordsSource = SourceBuffer->Channels.Num();
								EMeshBufferFormat SourceFormat = SourceBuffer->Channels[0].Format;

								check(SourceBuffer->Channels[0].ComponentCount == 2)

								CopyTexCoords(
									TexCoordData, TexCoordsFormat,
									SourceData, SourceFormat,
									NumTexCoords, NumTexCoordsSource,
									NumVerticesSource);
							}
							else if (NumVerticesSource)
							{
								FMemory::Memzero(TexCoordData, NumVerticesSource * TexCoordStride);
								check(false);
							}

							break;
						}
						case EBaseMeshBufferType::Tangent:
						{
							MUTABLE_CPUPROFILER_SCOPE(MergeLODMeshes_Tangent);

							uint8* TangentData = reinterpret_cast<uint8*>(ResultVertexBuffers.GetBufferData(1));
							const uint32 ResultDataStride = ResultVertexBuffers.GetElementSize(1);

							TangentData += VertexIndex * ResultDataStride;

							EMeshBufferFormat TargetTangentFormat = SkeletalMeshConversionInfo.bUseHighPrecisionTangentBasis ? EMeshBufferFormat::None : EMeshBufferFormat::PackedDirS8;

							check(!SkeletalMeshConversionInfo.bUseHighPrecisionTangentBasis); // Conversion to high precision Tangents is not supported

							if (SourceBuffer && SourceBuffer->Channels.Num() == 2)
							{
								if (TargetTangentFormat == SourceBuffer->Channels[0].Format)
								{
									check((VertexIndex + NumVerticesSource) * SourceBuffer->ElementSize <= SkeletalMeshConversionInfo.NumVertices * ResultDataStride);
									check(SourceBuffer->ElementSize == ResultDataStride);
									FMemory::Memcpy(TangentData, SourceBuffer->Data.GetData(), NumVerticesSource * ResultDataStride);
								}
								else
								{
									unimplemented();
								}
							}
							else if (NumVerticesSource > 0)
							{
								check(false)
							}

							break;
						}
						case EBaseMeshBufferType::Color:
						{
							MUTABLE_CPUPROFILER_SCOPE(MergeLODMeshes_Color);

							uint8* ColorData = reinterpret_cast<uint8*>(ResultVertexBuffers.GetBufferData(4));
							const uint32 ResultDataStride = ResultVertexBuffers.GetElementSize(4);

							ColorData += VertexIndex * ResultDataStride;

							check(SkeletalMeshConversionInfo.bHasVertexColors);

							if (SourceBuffer)
							{
								check((VertexIndex + NumVerticesSource) * SourceBuffer->ElementSize <= ResultNumVertices * ResultDataStride);
								check(SourceBuffer->ElementSize == ResultDataStride);

								FMemory::Memcpy(ColorData, SourceBuffer->Data.GetData(), NumVerticesSource * ResultDataStride);
							}
							else
							{
								FMemory::Memset(ColorData, 255, NumVerticesSource * ResultDataStride);
							}

							break;
						}
						case EBaseMeshBufferType::Skinning:
						{
							MUTABLE_CPUPROFILER_SCOPE(MergeLODMeshes_Skinning);

							uint8* SkinningData = reinterpret_cast<uint8*>(ResultVertexBuffers.GetBufferData(3));
							const uint32 SkinningDataStride = ResultVertexBuffers.GetElementSize(3);

							SkinningData += VertexIndex * SkinningDataStride;

							if (SourceBuffer && SourceBuffer->Channels.Num() == 2)
							{
								const int32 NumBoneInfluencesSource = SourceBuffer->Channels[0].ComponentCount;
								EMeshBufferFormat BoneIndexFormatSource = SourceBuffer->Channels[0].Format;
								EMeshBufferFormat BoneWeightFormatSource = SourceBuffer->Channels[1].Format;

								EMeshBufferFormat BoneIndexFormat = SkeletalMeshConversionInfo.bUse16BitBoneIndex ? EMeshBufferFormat::UInt16 : EMeshBufferFormat::UInt8;
								EMeshBufferFormat BoneWeightFormat = SkeletalMeshConversionInfo.bUse16BitBoneWeight ? EMeshBufferFormat::NUInt16 : EMeshBufferFormat::NUInt8;

								CopySkinWeights(
									SkinningData, SkeletalMeshConversionInfo.NumBoneInfluences, BoneIndexFormat, BoneWeightFormat,
									SourceBuffer->Data.GetData(), NumBoneInfluencesSource, BoneIndexFormatSource, BoneWeightFormatSource,
									NumVerticesSource);

							}
							else if (NumVerticesSource > 0)
							{
								FMemory::Memzero(SkinningData, NumVerticesSource * SkinningDataStride);
								check(false);
							}

							break;
						}

						default: check(false);
						}

						VertexIndex += NumVerticesSource;
					}

					check(VertexIndex == SkeletalMeshConversionInfo.NumVertices);

				});

		}

		// Cloth
		//-------------------
		{
			MUTABLE_CPUPROFILER_SCOPE(MergeLODMeshes_Cloth);

			Result->ClothSections.SetNum(SkeletalMeshConversionInfo.NumSurfaces);

			int32 SurfaceIndex = 0;
			for (int32 MeshIndex = 0; MeshIndex < NumMeshes; ++MeshIndex)
			{
				const TManagedPtr<const FMesh>& Mesh = Meshes[MeshIndex];
				if (!Mesh)
				{
					continue;
				}

				if (!Mesh->GetVertexCount() || !Mesh->GetIndexCount())
				{
					continue;
				}

				if (ensure(Result->ClothSections.IsValidIndex(SurfaceIndex)))
				{
					check(Mesh->ClothSections.Num() == 1);
					Result->ClothSections[SurfaceIndex] = Mesh->ClothSections[0];
				}

				++SurfaceIndex;
			}
		}

		// Mesh morphs
		//-------------------
		{
			MUTABLE_CPUPROFILER_SCOPE(MergeLODMeshes_Morphs);

			using namespace UE::MorphTargetVertexCodec;

			constexpr EMorphUsageFlags UsageFilter = EMorphUsageFlags::Merged;

			const int32 NumMorphs = SkeletalMeshConversionInfo.MorphNames.Num();

			// Compute memory requirements.	
			Result->Morph.Names.Reserve(NumMorphs);
			Result->Morph.Names.Append(SkeletalMeshConversionInfo.MorphNames);

			Result->Morph.MinimumValuePerMorph.SetNumUninitialized(NumMorphs);
			Result->Morph.MaximumValuePerMorph.SetNumUninitialized(NumMorphs);
			Result->Morph.BatchesPerMorph.SetNumZeroed(NumMorphs);
			Result->Morph.BatchStartOffsetPerMorph.SetNum(NumMorphs);
			Result->Morph.SurfacesInUsePerMorph.SetNum(NumMorphs);
			Result->Morph.UsageFlagsPerMorph.Init(EMorphUsageFlags::None, NumMorphs);

			Result->Morph.NumTotalBatches = 0;

			uint32 MergedDataBufferSizeInDwords = 0;
			float PositionPrecision = 0.0f;
			float TangentZPrecision = 0.0f;

			TArray<uint16> MorphIndicesToConvert;
			MorphIndicesToConvert.Reserve(NumMorphs);

			int32 NumCopyUnits = 0;

			// Merge Metadata.
			for (int32 MorphIndex = 0; MorphIndex < NumMorphs; ++MorphIndex)
			{
				const TArray<FSkeletalMeshConversionInfo::FSourceMorphInfo>& MorphInfos = SkeletalMeshConversionInfo.MorphNameToMorphData[MorphIndex];

				Result->Morph.SurfacesInUsePerMorph[MorphIndex].Reserve(MorphInfos.Num());
				Result->Morph.BatchStartOffsetPerMorph[MorphIndex] = Result->Morph.NumTotalBatches;

				Result->Morph.MaximumValuePerMorph[MorphIndex] = FVector4f(FLT_MIN, FLT_MIN, FLT_MIN, FLT_MIN);
				Result->Morph.MinimumValuePerMorph[MorphIndex] = FVector4f(FLT_MAX, FLT_MAX, FLT_MAX, FLT_MAX);

				for (const FSkeletalMeshConversionInfo::FSourceMorphInfo& MorphInfo : MorphInfos)
				{
					const FMesh* Mesh = Meshes[MorphInfo.MeshIndex].Get();
					if (!Mesh || !Mesh->Morph.UsageFlagsPerMorph.IsValidIndex(MorphInfo.MorphIndex))
					{
						check(false);
						continue;
					}

					const int32 SourceMorphIndex = MorphInfo.MorphIndex;

					if (EnumHasAnyFlags(Mesh->Morph.UsageFlagsPerMorph[MorphInfo.MorphIndex], UsageFilter))
					{
						Result->Morph.SurfacesInUsePerMorph[MorphIndex].Add(MorphInfo.SurfaceIndex);
						EnumAddFlags(Result->Morph.UsageFlagsPerMorph[MorphIndex], Mesh->Morph.UsageFlagsPerMorph[SourceMorphIndex]);

						const int32 SourceNumBatches = Mesh->Morph.BatchesPerMorph[SourceMorphIndex];
						Result->Morph.NumTotalBatches += SourceNumBatches;
						Result->Morph.BatchesPerMorph[MorphIndex] += SourceNumBatches;

						const FVector4f& SourceMaxValue = Mesh->Morph.MaximumValuePerMorph[SourceMorphIndex];
						const FVector4f& SourceMinValue = Mesh->Morph.MinimumValuePerMorph[SourceMorphIndex];

						Result->Morph.MaximumValuePerMorph[MorphIndex] =
							SourceMaxValue.ComponentMax(Result->Morph.MaximumValuePerMorph[MorphIndex]);

						Result->Morph.MinimumValuePerMorph[MorphIndex] =
							SourceMinValue.ComponentMin(Result->Morph.MinimumValuePerMorph[MorphIndex]);


						if (Mesh->MorphDataBuffer.Num())
						{
							const uint32 SourceMorphHeadersSize = NumBatchHeaderDwords * SourceNumBatches;

							TConstArrayView<uint32> HeadersDataView(
								Mesh->MorphDataBuffer.GetData() + Mesh->Morph.BatchStartOffsetPerMorph[SourceMorphIndex] * NumBatchHeaderDwords,
								SourceMorphHeadersSize);

							MergedDataBufferSizeInDwords += OpMeshMergeMorphsInternal::ComputeMorphAllocationRequirementsInDwords(HeadersDataView);

							++NumCopyUnits;
						}
					}

					PositionPrecision = Mesh->Morph.PositionPrecision;
					TangentZPrecision = Mesh->Morph.TangentZPrecision;
				}

				if (Result->Morph.BatchesPerMorph[MorphIndex] > 0)
				{
					MorphIndicesToConvert.Add(MorphIndex);
				}
			}

			Result->Morph.PositionPrecision = PositionPrecision;
			Result->Morph.TangentZPrecision = TangentZPrecision;

			if (NumCopyUnits > 0)
			{
				TArray<FCopyUnit> CopyUnits;
				CopyUnits.Reserve(NumCopyUnits);

				Result->MorphDataBuffer.SetNumUninitialized(MergedDataBufferSizeInDwords);

				uint32 ResultDataOffset = NumBatchHeaderDwords * Result->Morph.NumTotalBatches * sizeof(uint32);

				// Copy headers and prepare the CopyUnits.
				for (int32 MorphIndex : MorphIndicesToConvert)
				{
					int32 BatchOffset = Result->Morph.BatchStartOffsetPerMorph[MorphIndex];

					const TArray<FSkeletalMeshConversionInfo::FSourceMorphInfo>& MorphInfos = SkeletalMeshConversionInfo.MorphNameToMorphData[MorphIndex];
					for (const FSkeletalMeshConversionInfo::FSourceMorphInfo& MorphInfo : MorphInfos)
					{
						const FMesh* Mesh = Meshes[MorphInfo.MeshIndex].Get();

						if (!Mesh || !EnumHasAnyFlags(Mesh->Morph.UsageFlagsPerMorph[MorphInfo.MorphIndex], UsageFilter) || !Mesh->MorphDataBuffer.Num())
						{
							continue;
						}

						const int32 VertexIndexOffset = SkeletalMeshConversionInfo.VertexOffsetPerMesh[MorphInfo.MeshIndex];

						const int32 SourceMorphIndex = MorphInfo.MorphIndex;
						const int32 SourceNumBatches = Mesh->Morph.BatchesPerMorph[SourceMorphIndex];
						const uint32 SourceMorphHeadersSize = NumBatchHeaderDwords * SourceNumBatches;

						// Prepare the data to copy
						{
							uint32 SourceMorphDataOffset = 0;
							uint32 SourceMorphDataSize = 0;

							TConstArrayView<uint32> SourceHeadersDataView(
								Mesh->MorphDataBuffer.GetData() + Mesh->Morph.BatchStartOffsetPerMorph[SourceMorphIndex] * NumBatchHeaderDwords,
								SourceMorphHeadersSize);

							OpMeshMergeMorphsInternal::GetMorphDataOffsetAndSize(SourceHeadersDataView, SourceMorphDataOffset, SourceMorphDataSize);

							FCopyUnit& CopyUnit = CopyUnits.AddDefaulted_GetRef();
							CopyUnit.Source = reinterpret_cast<const uint8*>(Mesh->MorphDataBuffer.GetData()) + SourceMorphDataOffset * sizeof(uint32);
							CopyUnit.Dest = reinterpret_cast<uint8*>(Result->MorphDataBuffer.GetData()) + ResultDataOffset;
							CopyUnit.DataSize = SourceMorphDataSize * sizeof(uint32);
						}

						// Fix and copy headers
						int32 SourceBatchOffset = Mesh->Morph.BatchStartOffsetPerMorph[SourceMorphIndex];
						for (int32 SourceBatchIndex = 0; SourceBatchIndex < SourceNumBatches; ++SourceBatchIndex)
						{
							TConstArrayView<uint32> SourceHeadersDataView(
								Mesh->MorphDataBuffer.GetData() + SourceBatchOffset * NumBatchHeaderDwords,
								NumBatchHeaderDwords);

							TArrayView<uint32> ResultHeadersDataView(
								Result->MorphDataBuffer.GetData() + BatchOffset * NumBatchHeaderDwords,
								NumBatchHeaderDwords);

							FDeltaBatchHeader BatchHeader;
							ReadHeader(BatchHeader, SourceHeadersDataView);

							BatchHeader.DataOffset = ResultDataOffset;
							BatchHeader.IndexMin += VertexIndexOffset;

							WriteHeader(BatchHeader, ResultHeadersDataView);

							const int32 NumBatchDwords = CalculateBatchDwords(BatchHeader);
							ResultDataOffset += NumBatchDwords * sizeof(uint32);

							++SourceBatchOffset;
							++BatchOffset;
						}
					}
				}

				check(ResultDataOffset == MergedDataBufferSizeInDwords * sizeof(uint32));

				constexpr uint32 NumBatchElems = 1 << 14;
				const uint32 NumElements = ResultDataOffset - NumBatchHeaderDwords * Result->Morph.NumTotalBatches * (uint32)sizeof(uint32);
				const uint32 NumBatches = FMath::DivideAndRoundUp(NumElements, NumBatchElems);

				ParallelExecutionUtils::InvokeBatchParallelFor(NumBatches,
					[
						CopyUnits = TConstArrayView<FCopyUnit>(CopyUnits), NumElements, NumBatchElems
					](int32 BatchId)
					{
						uint32 TargetOffset = BatchId * NumBatchElems;

						const int32 NumCopyUnits = CopyUnits.Num();

						int32 BytesToCopy = FMath::Min(NumBatchElems, NumElements - TargetOffset);
						uint32 BatchOffset = 0;

						for (int32 Index = 0; Index < NumCopyUnits && BytesToCopy > 0; ++Index)
						{
							FCopyUnit CopyUnit = CopyUnits[Index];

							if (TargetOffset > BatchOffset + CopyUnit.DataSize)
							{
								BatchOffset += CopyUnit.DataSize;
								continue;
							}

							const int32 SourceOffset = TargetOffset - BatchOffset;
							const int32 DataToCopy = FMath::Min((int32)CopyUnit.DataSize - SourceOffset, BytesToCopy);

							FMemory::Memcpy(CopyUnit.Dest + SourceOffset, CopyUnit.Source + SourceOffset, DataToCopy);

							TargetOffset += DataToCopy;

							BytesToCopy -= DataToCopy;
							BatchOffset += CopyUnit.DataSize;
						}
					});
			}
		}

		// SkinWeightProfiles
		//-------------------
		SkeletalMeshConversionUtils::MeshMergeSkinWeightProfiles(*Result, Meshes);

		// Append Surfaces
		{
			MUTABLE_CPUPROFILER_SCOPE(MergeLODMeshes_AppendSurfaces);

			int32 LastVertex = 0;
			int32 LastIndex = 0;
			int32 SurfaceIndex = 0;
			int32 LastBoneMapIndex = 0;

			Result->Surfaces.SetNum(SkeletalMeshConversionInfo.NumSurfaces);

			for (int32 MeshIndex = 0; MeshIndex < NumMeshes; ++MeshIndex)
			{
				const TManagedPtr<const FMesh>& Mesh = Meshes[MeshIndex];
				if (!Mesh)
				{
					continue;
				}

				if (!Mesh->GetVertexCount() || !Mesh->GetIndexCount())
				{
					continue;
				}

				if (!Mesh->Skeleton)
				{
					check(false);
					continue;
				}

				FMeshSurface& NewSurface = Result->Surfaces[SurfaceIndex++];
				NewSurface = Mesh->Surfaces[0];

				for (FSurfaceSubMesh& SubMesh : NewSurface.SubMeshes)
				{
					SubMesh.VertexBegin += LastVertex;
					SubMesh.VertexEnd += LastVertex;
					SubMesh.IndexBegin += LastIndex;
					SubMesh.IndexEnd += LastIndex;
				}

				LastVertex += SkeletalMeshConversionInfo.NumVerticesPerMesh[MeshIndex];
				LastIndex += SkeletalMeshConversionInfo.NumIndicesPerMesh[MeshIndex];

				// Update BoneMap
				NewSurface.BoneMapIndex += LastBoneMapIndex;
				LastBoneMapIndex += Mesh->BoneMap.Num();
			}
		}
	}

	/** Appends InPhysicsBody to OutPhysicsBody removing Bodies that are equal and their properties are identical.
	  * @return true if OutPhysicsBody was modified.
	  */
	static bool AppendPhysicsBodiesUnique(FPhysicsBody& OutPhysicsBody, const FPhysicsBody& InPhysicsBody)
	{
		TArray<FName>& OutBones = OutPhysicsBody.BodiesBoneNames;
		TArray<FPhysicsBodyAggregate>& OutBodies = OutPhysicsBody.Bodies;

		const TArray<FName>& InBones = InPhysicsBody.BodiesBoneNames;
		const TArray<FPhysicsBodyAggregate>& InBodies = InPhysicsBody.Bodies;

		const int32 InBodyCount = InPhysicsBody.GetBodyCount();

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
	}

	void PrepareInitialGenerationData(FSkeletalMesh& SkeletalMesh)
	{
		MUTABLE_CPUPROFILER_SCOPE(PrepareInitialGenerationData);

		FSkeletalMeshInitialGenerationData& InitialGenerationData = SkeletalMesh.InitialGenerationData;

		const int32 NumLODs = SkeletalMesh.LODs.Num();
		const int32 FirstLODAvailable = SkeletalMesh.FirstLODAvailable;

		InitialGenerationData.LODs.Reset();
		InitialGenerationData.LODs.SetNum(NumLODs);
		InitialGenerationData.GlobalBoneNames.Reset();
		InitialGenerationData.BonePoses.Reset();
		InitialGenerationData.ActiveBones.Reset();
		InitialGenerationData.BoneMaps.Reset();
		InitialGenerationData.SkeletonObjects.Reset();
		InitialGenerationData.Sockets.Reset();
		InitialGenerationData.PhysicsAssets.Reset();
		InitialGenerationData.PhysicsBody = nullptr;
		InitialGenerationData.AssetUserData.Reset();

		// Meshes without geometry do not contribute to the generation data. Same criteria as the one used when merging
		// the meshes of a LOD, so that the gathered BoneMaps ranges match the BoneMapIndex of the merged surfaces.
		// See MergeLODMeshesForConversion.
		auto GetGatherableMesh = [](const TManagedPtr<const FMesh>& Mesh) -> const FMesh*
			{
				if (!Mesh)
				{
					return nullptr;
				}

				check(!Mesh->IsReference());

				return Mesh->GetVertexCount() && Mesh->GetIndexCount() ? Mesh.Get() : nullptr;
			};

		// First pass. Count the amount of bones to be gathered to allocate all arrays once.
		int32 NumBoneMaps = 0;
		int32 NumBonePoses = 0;
		int32 EstimatedNumBonePoses = 0;

		for (int32 LODIndex = FirstLODAvailable; LODIndex < NumLODs; ++LODIndex)
		{
			const TManagedPtr<const FLOD>& LOD = SkeletalMesh.LODs[LODIndex];
			if (!LOD)
			{
				continue;
			}

			int32 NumBonePosesInLOD = 0;

			for (const TManagedPtr<const FMesh>& MeshPtr : LOD->Meshes)
			{
				const FMesh* Mesh = GetGatherableMesh(MeshPtr);
				if (!Mesh || !Mesh->Skeleton)
				{
					continue;
				}

				NumBoneMaps += Mesh->BoneMap.Num();
				NumBonePosesInLOD += Mesh->BonePoses.Num();
				EstimatedNumBonePoses = FMath::Max(EstimatedNumBonePoses, Mesh->BonePoses.Num());
			}

			NumBonePoses += NumBonePosesInLOD;
		}

		InitialGenerationData.BoneMaps.Reserve(NumBoneMaps);
		InitialGenerationData.ActiveBones.Reserve(NumBonePoses);

		// Meshes usually share a substantial part of their bone hierarchy. 
		// Double the number of bones of the Mesh with the higher count for the final estimate. 
		EstimatedNumBonePoses = EstimatedNumBonePoses * 2;

		InitialGenerationData.GlobalBoneNames.Reserve(EstimatedNumBonePoses);

		// Index of each bone name in the GlobalBoneNames array.
		TMap<FName, uint16> BoneNameToGlobalBone;
		BoneNameToGlobalBone.Reserve(EstimatedNumBonePoses);

		// Auxiliary arrays, 1:1 with GlobalBoneNames. Used to keep the pose of the mesh with the highest priority,
		// and to know if a bone has already been added to the active bones of the current LOD.
		TArray<FTransform3f> BoneTransforms;
		TArray<int8> BonePosePriorities;
		TArray<EBoneUsageFlags> BonePoseUsageFlags;
		TArray<int32> BoneLastLOD;

		BoneTransforms.Reserve(EstimatedNumBonePoses);
		BonePosePriorities.Reserve(EstimatedNumBonePoses);
		BonePoseUsageFlags.Reserve(EstimatedNumBonePoses);
		BoneLastLOD.Reserve(EstimatedNumBonePoses);

		// Physics bodies of all the meshes, merged into a single body.
		TManagedPtr<FPhysicsBody> PhysicsBody;

		// Bodies already merged into PhysicsBody. Meshes, specially the ones of different LODs, often share the same body.
		TSet<const FPhysicsBody*> MergedPhysicsBodies;

		// Same criteria as the one used when merging the meshes of a LOD. See MergeLODMeshesForConversion.
		auto ComputeBoneMergePriority = [](EBoneUsageFlags BoneUsageFlags)
			{
				return (EnumHasAnyFlags(BoneUsageFlags, EBoneUsageFlags::Skinning) ? 1 : 0) +
					(EnumHasAnyFlags(BoneUsageFlags, EBoneUsageFlags::Reshaped) ? 1 : 0);
			};

		// Second pass. Gather the bone maps, active bones and bone poses.
		for (int32 LODIndex = FirstLODAvailable; LODIndex < NumLODs; ++LODIndex)
		{
			const TManagedPtr<const FLOD>& LOD = SkeletalMesh.LODs[LODIndex];
			if (!LOD)
			{
				continue;
			}

			const int32 FirstBoneMap = InitialGenerationData.BoneMaps.Num();
			const int32 FirstActiveBone = InitialGenerationData.ActiveBones.Num();

			for (const TManagedPtr<const FMesh>& MeshPtr : LOD->Meshes)
			{
				const FMesh* Mesh = GetGatherableMesh(MeshPtr);
				if (!Mesh)
				{
					continue;
				}

				// Add the skeletons to be merged into the final skeleton
				for (const UE::Tasks::TTask<TStrongObjectPtr<USkeleton>>& SkeletonObject : Mesh->SkeletonObjects)
				{
					InitialGenerationData.SkeletonObjects.AddUnique(SkeletonObject);
				}

				// Add sockets. Same criteria as the one used when merging the meshes of a LOD.
				for (const FMeshSocket& Socket : Mesh->Sockets)
				{
					FMeshSocket* FoundSocket = InitialGenerationData.Sockets.FindByPredicate(
						[SocketName = Socket.SocketName](const FMeshSocket& Other) { return Other.SocketName == SocketName; });

					if (!FoundSocket)
					{
						InitialGenerationData.Sockets.Add(Socket);
					}
					else if (FoundSocket->Priority < Socket.Priority)
					{
						*FoundSocket = Socket;
					}
				}

				// Add physics assets and asset user data
				for (const UE::Tasks::TTask<TStrongObjectPtr<UPhysicsAsset>>& PhysicsAsset : Mesh->PhysicsAssets)
				{
					InitialGenerationData.PhysicsAssets.AddUnique(PhysicsAsset);
				}

				for (const UE::Tasks::TTask<TStrongObjectPtr<UAssetUserData>>& AssetUserData : Mesh->AssetUserData)
				{
					InitialGenerationData.AssetUserData.AddUnique(AssetUserData);
				}

				// Merge the physics body into the physics body of the SkeletalMesh. Merging a body already merged does
				// not add anything to it, skip it.
				if (TManagedPtr<const FPhysicsBody> MeshPhysicsBody = Mesh->GetPhysicsBody())
				{
					bool bAlreadyMerged = false;
					MergedPhysicsBodies.Add(MeshPhysicsBody.Get(), &bAlreadyMerged);

					if (!bAlreadyMerged)
					{
						if (PhysicsBody)
						{
							PhysicsBody->bBodiesModified =
								AppendPhysicsBodiesUnique(*PhysicsBody.Get(), *MeshPhysicsBody.Get()) ||
								PhysicsBody->bBodiesModified || MeshPhysicsBody->bBodiesModified;
						}
						else
						{
							PhysicsBody = MeshPhysicsBody->Clone();
						}
					}
				}

				const FSkeleton* Skeleton = Mesh->Skeleton.Get();
				if (!Skeleton)
				{
					continue;
				}

				const TArray<FName>& BoneNames = Skeleton->BoneNames;

				// Add active bones and poses
				for (const FMesh::FBonePose& BonePose : Mesh->BonePoses)
				{
					const FName BoneName = BoneNames[BonePose.BoneId.Index];

					const uint16* FoundGlobalBone = BoneNameToGlobalBone.Find(BoneName);
					if (!FoundGlobalBone)
					{
						check(InitialGenerationData.GlobalBoneNames.Num() < MAX_uint16);
						const uint16 GlobalBone = static_cast<uint16>(InitialGenerationData.GlobalBoneNames.Num());

						BoneNameToGlobalBone.Add(BoneName, GlobalBone);

						InitialGenerationData.GlobalBoneNames.Add(BoneName);
						InitialGenerationData.ActiveBones.Add(GlobalBone);

						BoneTransforms.Add(BonePose.BoneTransform);
						BonePosePriorities.Add(BonePose.BonePosePriority);
						BonePoseUsageFlags.Add(BonePose.BoneUsageFlags);
						BoneLastLOD.Add(LODIndex);

						continue;
					}

					const uint16 GlobalBone = *FoundGlobalBone;

					// A bone may be used by more than one mesh of the LOD. Add it to the active bones only once.
					if (BoneLastLOD[GlobalBone] != LODIndex)
					{
						BoneLastLOD[GlobalBone] = LODIndex;
						InitialGenerationData.ActiveBones.Add(GlobalBone);
					}

					// Keep the pose of the mesh with the highest priority.
					const int32 GlobalBonePriority = ComputeBoneMergePriority(BonePoseUsageFlags[GlobalBone]);
					const int32 BonePriority = ComputeBoneMergePriority(BonePose.BoneUsageFlags);

					if (GlobalBonePriority < BonePriority ||
						(GlobalBonePriority == BonePriority && BonePosePriorities[GlobalBone] < BonePose.BonePosePriority))
					{
						BoneTransforms[GlobalBone] = BonePose.BoneTransform;
						BonePosePriorities[GlobalBone] = BonePose.BonePosePriority;
						EnumAddFlags(BonePoseUsageFlags[GlobalBone], BonePose.BoneUsageFlags);
					}
				}

				// Append the BoneMap of the mesh to the BoneMaps of the LOD. All bones in the BoneMap are expected
				// to be part of the pose of the mesh, and therefore already added to the global bones.
				for (FBoneIdOrIndex Bone : Mesh->BoneMap)
				{
					const uint16* FoundGlobalBone = BoneNameToGlobalBone.Find(BoneNames[Bone.Index]);
					check(FoundGlobalBone);

					InitialGenerationData.BoneMaps.Add(FoundGlobalBone ? *FoundGlobalBone : 0);
				}
			}

			FSkeletalMeshLODInitialGenerationData& LODData = InitialGenerationData.LODs[LODIndex];
			LODData.FirstBoneMap = FirstBoneMap;
			LODData.BoneMapCount = InitialGenerationData.BoneMaps.Num() - FirstBoneMap;
			LODData.FirstActiveBone = FirstActiveBone;
			LODData.ActiveBoneCount = InitialGenerationData.ActiveBones.Num() - FirstActiveBone;
		}

		InitialGenerationData.PhysicsBody = PhysicsBody;

		// Compute the final pose of each bone. Done once all poses are resolved to avoid inverting overridden poses.
		const int32 NumGlobalBones = BoneTransforms.Num();

		InitialGenerationData.BonePoses.SetNumUninitialized(NumGlobalBones);
		for (int32 GlobalBone = 0; GlobalBone < NumGlobalBones; ++GlobalBone)
		{
			InitialGenerationData.BonePoses[GlobalBone] = BoneTransforms[GlobalBone].Inverse().ToMatrixWithScale();
		}

		{
			MUTABLE_CPUPROFILER_SCOPE(PrepareInitialGenerationData_Bounds);

			// Measured on the lowest detail resident LOD. Non resident LODs are streamed in later on, so
			// their meshes carry no vertex data to measure.
			for (int32 LODIndex = NumLODs - 1; LODIndex >= SkeletalMesh.FirstLODResident; --LODIndex)
			{
				const TManagedPtr<const FLOD>& LOD = SkeletalMesh.LODs[LODIndex];
				if (!LOD)
				{
					continue;
				}

				// Init instead of ForceInit, so that the origin is not part of the bounds. Measured the
				// same way the Skeletal Mesh importer does.
				FBox BoundingBox;
				BoundingBox.Init();

				for (const TManagedPtr<const FMesh>& MeshPtr : LOD->Meshes)
				{
					const FMesh* Mesh = GetGatherableMesh(MeshPtr);
					if (!Mesh)
					{
						continue;
					}
					const int32 NumVertices = Mesh->GetVertexCount();

					MeshBufferIteratorConst<EMeshBufferFormat::Float32, float, 3> PositionIter(Mesh->GetVertexBuffers(), EMeshBufferSemantic::Position);
					if (NumVertices == 0 || !PositionIter.ptr())
					{
						continue;
					}

					TConstArrayView<FVector3f> PositionsView(reinterpret_cast<const FVector3f*>(PositionIter.ptr()), NumVertices);
					for (int32 VertexIndex = 0; VertexIndex < NumVertices; ++VertexIndex)
					{
						BoundingBox += FVector(PositionsView[VertexIndex]);
					}
				}

				SkeletalMesh.Bounds = FBoxSphereBounds(BoundingBox);
				break;
			}
		}
	}


	bool InitSkeletalMeshLODRenderData(USkeletalMesh& OutSkeletalMesh, const FSkeletalMesh& InSkeletalMesh, const int32 LODIndex,
		bool bIsStreaming, bool& bOutMarkRenderStateDirty, const TConstArrayView<int32>& RenderToMutableMeshIndexMap)
	{
		MUTABLE_CPUPROFILER_SCOPE(InitLODRenderData);

		const int32 NumLODs = InSkeletalMesh.LODs.Num();

		FSkeletalMeshRenderData* RenderData = OutSkeletalMesh.GetResourceForRendering();
		if (bIsStreaming && CVarRollbackStreamingLODInitAcceptsPartialMesh.GetValueOnAnyThread())
		{
			// Streamed meshes only hold the LODs up to the requested one.
			if (!RenderData || !RenderData->LODRenderData.IsValidIndex(LODIndex) || !InSkeletalMesh.LODs.IsValidIndex(LODIndex))
			{
				return false;
			}
		}
		else if (!RenderData || RenderData->LODRenderData.Num() != NumLODs)
		{
			return false;
		}

		const TManagedPtr<const FLOD>& LOD = InSkeletalMesh.LODs[LODIndex];
		if (!LOD)
		{
			check(false);
			return false;
		}


		FSkeletalMeshConversionInfo SkeletalMeshConversionInfo = GatherCommonBuffersInfo(LOD->Meshes);


		FSkeletalMeshLODRenderData& LODResource = RenderData->LODRenderData[LODIndex];

		bool bAllowCPUAccess = false;

		// Keep LODRenderData settings if already initialized (Streaming).
		if (bIsStreaming)
		{
			SkeletalMeshConversionInfo.NumTexCoords = LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.GetNumTexCoords();
			SkeletalMeshConversionInfo.bUseFullPrecisionUVs = LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.GetUseFullPrecisionUVs();
			SkeletalMeshConversionInfo.bUseHighPrecisionTangentBasis = LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.GetUseHighPrecisionTangentBasis();
			SkeletalMeshConversionInfo.NumBoneInfluences = LODResource.SkinWeightVertexBuffer.GetMaxBoneInfluences();
			SkeletalMeshConversionInfo.bUse16BitBoneIndex = LODResource.SkinWeightVertexBuffer.Use16BitBoneIndex();
			SkeletalMeshConversionInfo.bUse16BitBoneWeight = LODResource.SkinWeightVertexBuffer.Use16BitBoneWeight();
			SkeletalMeshConversionInfo.bHasVertexColors = OutSkeletalMesh.GetHasVertexColors();

			check(SkeletalMeshConversionInfo.IndexSize <= LODResource.MultiSizeIndexContainer.GetDataTypeSize()); // Formats can only shrink when streaming LODs.
			SkeletalMeshConversionInfo.IndexSize = LODResource.MultiSizeIndexContainer.GetDataTypeSize();

			bAllowCPUAccess = OutSkeletalMesh.NeedCPUData(LODIndex);
		}
		else
		{
			if (ensure(InSkeletalMesh.bAllowCPUAccess.IsValidIndex(LODIndex)))
			{
				bAllowCPUAccess = InSkeletalMesh.bAllowCPUAccess[LODIndex]; // || FSkeletalMeshLODRenderData::ShouldForceKeepCPUResources();
			}
		}

		const uint32 NumVerticesToInit = SkeletalMeshConversionInfo.bIsDescriptor ? 1 : SkeletalMeshConversionInfo.NumVertices;

		// Positions
		LODResource.StaticVertexBuffers.PositionVertexBuffer.Init(NumVerticesToInit, bAllowCPUAccess);
		LODResource.StaticVertexBuffers.PositionVertexBuffer.SetMetaData(LODResource.StaticVertexBuffers.PositionVertexBuffer.GetStride(), SkeletalMeshConversionInfo.NumVertices);

		// Tangent and Texture coords
		LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.SetUseFullPrecisionUVs(SkeletalMeshConversionInfo.bUseFullPrecisionUVs);
		LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.SetUseHighPrecisionTangentBasis(SkeletalMeshConversionInfo.bUseHighPrecisionTangentBasis);
		LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.Init(NumVerticesToInit, SkeletalMeshConversionInfo.NumTexCoords, bAllowCPUAccess);
		LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.SetMetaData(SkeletalMeshConversionInfo.NumTexCoords, SkeletalMeshConversionInfo.NumVertices, SkeletalMeshConversionInfo.bUseFullPrecisionUVs, SkeletalMeshConversionInfo.bUseHighPrecisionTangentBasis);

		// Colors (Optional)
		if (SkeletalMeshConversionInfo.bHasVertexColors)
		{
			LODResource.StaticVertexBuffers.ColorVertexBuffer.Init(NumVerticesToInit, bAllowCPUAccess);
			LODResource.StaticVertexBuffers.ColorVertexBuffer.SetMetaData(LODResource.StaticVertexBuffers.ColorVertexBuffer.GetStride(), SkeletalMeshConversionInfo.NumVertices);

			OutSkeletalMesh.SetHasVertexColors(true);
		}

		// Skin Weights
		{
			LODResource.SkinWeightVertexBuffer.SetUse16BitBoneIndex(SkeletalMeshConversionInfo.bUse16BitBoneIndex);
			LODResource.SkinWeightVertexBuffer.SetUse16BitBoneWeight(SkeletalMeshConversionInfo.bUse16BitBoneWeight);
			LODResource.SkinWeightVertexBuffer.SetNeedsCPUAccess(bAllowCPUAccess);

			FSkinWeightDataVertexBuffer* VertexBuffer = LODResource.SkinWeightVertexBuffer.GetDataVertexBuffer();

			VertexBuffer->SetMaxBoneInfluences(SkeletalMeshConversionInfo.NumBoneInfluences);
			SkeletalMeshConversionInfo.NumBoneInfluences = VertexBuffer->GetMaxBoneInfluences();

			VertexBuffer->SetMetaData(SkeletalMeshConversionInfo.NumVertices, SkeletalMeshConversionInfo.NumBoneInfluences, SkeletalMeshConversionInfo.bUse16BitBoneIndex, SkeletalMeshConversionInfo.bUse16BitBoneWeight);

			if (VertexBuffer->GetVariableBonesPerVertex())
			{
				FSkinWeightLookupVertexBuffer* LookUpVertexBuffer = const_cast<FSkinWeightLookupVertexBuffer*>(LODResource.SkinWeightVertexBuffer.GetLookupVertexBuffer());
				LookUpVertexBuffer->SetMetaData(SkeletalMeshConversionInfo.NumVertices);
			}
		}

		{
			if (!LODResource.MultiSizeIndexContainer.IsIndexBufferValid())
			{
				LODResource.MultiSizeIndexContainer.CreateIndexBuffer(SkeletalMeshConversionInfo.IndexSize);
			}

			LODResource.MultiSizeIndexContainer.GetIndexBuffer()->SetMetaData(SkeletalMeshConversionInfo.NumIndices);
			
			auto HasUsableMesh = [&LOD](int32 MeshIndex) -> bool
			{
				return LOD->Meshes.IsValidIndex(MeshIndex) &&
					LOD->Meshes[MeshIndex] &&
					LOD->Meshes[MeshIndex]->GetVertexCount() &&
					LOD->Meshes[MeshIndex]->GetIndexCount();
			};

			if (!SkeletalMeshConversionInfo.bIsDescriptor || bIsStreaming)
			{
				// UE-363228: Add a collapsed triangle whenever instead of disabling missing sections
				bool bAddCollapsedTriangle = false;
				for (int32 SectionIndex = 0; SectionIndex < LODResource.RenderSections.Num(); ++SectionIndex)
				{
					const int32 MeshIndex = RenderToMutableMeshIndexMap[SectionIndex];
					if (!HasUsableMesh(MeshIndex))
					{
						bAddCollapsedTriangle = true;
						break;
					}
				}

				// Don't assume the buffer is empty, otherwise we may add extra elements using Insert(). 
				const int32 NumIndices = SkeletalMeshConversionInfo.NumIndices + 3 * (int32)bAddCollapsedTriangle;
				LODResource.MultiSizeIndexContainer.GetIndexBuffer()->Empty(NumIndices);
				LODResource.MultiSizeIndexContainer.GetIndexBuffer()->Insert(0, NumIndices);

				if (bAddCollapsedTriangle)
				{
					FMemory::Memzero(LODResource.MultiSizeIndexContainer.GetIndexBuffer()->GetPointerTo(SkeletalMeshConversionInfo.NumIndices), 3 * SkeletalMeshConversionInfo.IndexSize);
				}
			}

			for (int32 SectionIndex = 0; SectionIndex < LODResource.RenderSections.Num(); ++SectionIndex)
			{
				FSkelMeshRenderSection& Section = LODResource.RenderSections[SectionIndex];

				const int32 MeshIndex = RenderToMutableMeshIndexMap[SectionIndex];

				if (HasUsableMesh(MeshIndex))
				{
					TManagedPtr<const FMesh> Mesh = LOD->Meshes[MeshIndex];

					const int32 NumVertices = Mesh->GetVertexCount();
					const int32 NumIndices = Mesh->GetIndexCount();

					bOutMarkRenderStateDirty |= Section.NumVertices != NumVertices;
					Section.NumVertices = NumVertices;

					check(NumIndices % 3 == 0);
					const int32 NumTriangles = NumIndices / 3;

					bOutMarkRenderStateDirty |= Section.NumTriangles != NumTriangles;
					Section.NumTriangles = NumTriangles;

					bOutMarkRenderStateDirty |= Section.BaseIndex != SkeletalMeshConversionInfo.IndexOffsetPerMesh[MeshIndex];
					Section.BaseIndex = SkeletalMeshConversionInfo.IndexOffsetPerMesh[MeshIndex];
					check((SkeletalMeshConversionInfo.IndexOffsetPerMesh[MeshIndex] + NumIndices) * SkeletalMeshConversionInfo.IndexSize <= LODResource.MultiSizeIndexContainer.GetIndexBuffer()->GetResourceDataSize());

					bOutMarkRenderStateDirty |= Section.BaseVertexIndex != SkeletalMeshConversionInfo.VertexOffsetPerMesh[MeshIndex];
					Section.BaseVertexIndex = SkeletalMeshConversionInfo.VertexOffsetPerMesh[MeshIndex];

					if (!bIsStreaming)
					{
						Section.bCastShadow = Mesh->Surfaces[0].bCastShadow;
						Section.bRecomputeTangent = Mesh->Surfaces[0].bRecomputeTangent;
						Section.RecomputeTangentsVertexMaskChannel = ConvertRecomputeTangentsVertexMaskChannel(Mesh->Surfaces[0].RecomputeTangentsVertexMaskChannel);
						Section.MaxBoneInfluences = SkeletalMeshConversionInfo.NumBoneInfluences; // TODO: Replace with when initial generation goes through this same path. SkeletalMeshConversionInfo.NumBoneInfluencesPerMesh[MeshIndex];
					}
				}
				else
				{
					// Section.bDisabled = true; // UE-363228: Disabling sections after the mesh is generated produces visual artifacts.

					// Only report the section as modified if the values actually change. 
					bOutMarkRenderStateDirty |= Section.NumTriangles != 1
						|| Section.NumVertices != 0
						|| Section.BaseIndex != SkeletalMeshConversionInfo.NumIndices
						|| Section.BaseVertexIndex != 0;

					Section.NumTriangles = 1; // UE-363228: Add collapsed triangle to avoid visual artifacts
					Section.NumVertices = 0;
					Section.BaseIndex = SkeletalMeshConversionInfo.NumIndices;
					Section.BaseVertexIndex = 0;
				}
			}
		}

		if (!SkeletalMeshConversionInfo.bIsDescriptor)
		{
			TArray<EBaseMeshBufferType> BufferTypesToConvert;
			BufferTypesToConvert.Reserve(EBaseMeshBufferType::NumTypes);

			// ParallelFor may execute the first buffer sync. Process Skin Weights since they are slower to convert to avoid over subscription
			BufferTypesToConvert.Add(EBaseMeshBufferType::Skinning);

			BufferTypesToConvert.Add(EBaseMeshBufferType::Position);
			BufferTypesToConvert.Add(EBaseMeshBufferType::Tangent);
			BufferTypesToConvert.Add(EBaseMeshBufferType::TexCoords);

			if (SkeletalMeshConversionInfo.bHasVertexColors)
			{
				BufferTypesToConvert.Add(EBaseMeshBufferType::Color);
			}

			BufferTypesToConvert.Add(EBaseMeshBufferType::Indices);

			// Unlimited bone influences go through a slow path due to missing API. Mutable data -> Raw SkinWeights -> SkinWeightVertexBuffer
			TArray<FSkinWeightInfo> TempSkinWeights;

			const bool bIsVariableBonesPerVertex = LODResource.SkinWeightVertexBuffer.GetDataVertexBuffer()->GetVariableBonesPerVertex();
			if (bIsVariableBonesPerVertex)
			{
				TempSkinWeights.SetNumZeroed(SkeletalMeshConversionInfo.NumVertices);
			}
			else
			{
				LODResource.SkinWeightVertexBuffer.GetDataVertexBuffer()->Init(SkeletalMeshConversionInfo.NumVertices * SkeletalMeshConversionInfo.NumBoneInfluences, NumVerticesToInit);
			}

			ParallelExecutionUtils::InvokeBatchParallelForUnbalanced(BufferTypesToConvert.Num(), [
				BufferTypes = TConstArrayView<EBaseMeshBufferType>(BufferTypesToConvert),
				TempSkinWeights = TArrayView<FSkinWeightInfo>(TempSkinWeights),
				&SkeletalMeshConversionInfo,
				&LODResource](int32 BufferTypeIndex)
				{
					EBaseMeshBufferType BufferType = BufferTypes[BufferTypeIndex];


					const TArray<const FMeshBuffer*>& SourceBuffers = SkeletalMeshConversionInfo.SourceBuffersByType[BufferType].Buffers;
					const int32 NumSourceBuffers = SourceBuffers.Num();

					check(SkeletalMeshConversionInfo.NumVerticesPerMesh.Num() == NumSourceBuffers);
					check(SkeletalMeshConversionInfo.NumIndicesPerMesh.Num() == NumSourceBuffers);

					const int32 NumVertices = SkeletalMeshConversionInfo.NumVertices;
					if (BufferType == EBaseMeshBufferType::Indices)
					{
						MUTABLE_CPUPROFILER_SCOPE(InitLODRenderData_Indices);

						uint8* DestIndexData = reinterpret_cast<uint8*>(LODResource.MultiSizeIndexContainer.GetIndexBuffer()->GetPointerTo(0));
						const int32 DestIndexSize = LODResource.MultiSizeIndexContainer.GetDataTypeSize();
						const EMeshBufferFormat DestIndexFormat = DestIndexSize == 4 ? EMeshBufferFormat::UInt32 : EMeshBufferFormat::UInt16;


						uint32 BaseIndex = 0;
						for (int32 BufferIndex = 0; BufferIndex < NumSourceBuffers; ++BufferIndex)
						{
							const FMeshBuffer* SourceBuffer = SourceBuffers[BufferIndex];
							if (!SourceBuffer)
							{
								continue;
							}

							EMeshBufferFormat SourceFormat = SourceBuffer->Channels[0].Format;

							const int32 NumIndicesSource = SkeletalMeshConversionInfo.NumIndicesPerMesh[BufferIndex];
							const uint32 BaseVertex = SkeletalMeshConversionInfo.VertexOffsetPerMesh[BufferIndex];

							CopyIndices(
								DestIndexData + BaseIndex * DestIndexSize, DestIndexFormat,
								SourceBuffer->Data.GetData(), SourceFormat,
								BaseVertex,
								NumIndicesSource);

							BaseIndex += NumIndicesSource;
						}

						return;
					}

					for (int32 BufferIndex = 0; BufferIndex < NumSourceBuffers; ++BufferIndex)
					{
						const FMeshBuffer* SourceBuffer = SourceBuffers[BufferIndex];
						const int32 NumVerticesSource = SkeletalMeshConversionInfo.NumVerticesPerMesh[BufferIndex];
						const int32 BaseVertexIndex = SkeletalMeshConversionInfo.VertexOffsetPerMesh[BufferIndex];

						switch (BufferType)
						{
						case EBaseMeshBufferType::Position:
						{
							MUTABLE_CPUPROFILER_SCOPE(InitLODRenderData_Position);

							uint8* PositionData = reinterpret_cast<uint8*>(LODResource.StaticVertexBuffers.PositionVertexBuffer.GetVertexData());
							const int32 PositionStride = LODResource.StaticVertexBuffers.PositionVertexBuffer.GetStride();

							PositionData += BaseVertexIndex * PositionStride;

							if (SourceBuffer)
							{
								check((BaseVertexIndex + NumVerticesSource) * (int32)SourceBuffer->ElementSize <= NumVertices * PositionStride);
								check(SourceBuffer->ElementSize == PositionStride);

								FMemory::Memcpy(PositionData, SourceBuffer->Data.GetData(), NumVerticesSource * PositionStride);
							}
							else if (NumVerticesSource > 0) // Mesh without Positions?
							{
								FMemory::Memzero(PositionData, NumVerticesSource * PositionStride);
								check(false);
							}

							break;
						}
						case EBaseMeshBufferType::TexCoords:
						{
							MUTABLE_CPUPROFILER_SCOPE(InitLODRenderData_TexCoords);

							uint8* TexCoordData = reinterpret_cast<uint8*>(LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.GetTexCoordData());
							const int32 TexCoordsStride = LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.GetTexCoordSize() / NumVertices;

							TexCoordData += BaseVertexIndex * TexCoordsStride;

							if (SourceBuffer)
							{
								const int32 NumTexCoords = SkeletalMeshConversionInfo.NumTexCoords;
								EMeshBufferFormat TexCoordsFormat = SkeletalMeshConversionInfo.bUseFullPrecisionUVs ? EMeshBufferFormat::Float32 : EMeshBufferFormat::Float16;

								const uint8* SourceData = SourceBuffer->Data.GetData();
								const int32 NumTexCoordsSource = SourceBuffer->Channels.Num();
								EMeshBufferFormat SourceFormat = SourceBuffer->Channels[0].Format;

								CopyTexCoords(
									TexCoordData, TexCoordsFormat,
									SourceData, SourceFormat,
									NumTexCoords, NumTexCoordsSource,
									NumVerticesSource);
							}
							else if (NumVerticesSource)
							{
								FMemory::Memzero(TexCoordData, NumVerticesSource * TexCoordsStride);
								check(false);
							}

							break;
						}
						case EBaseMeshBufferType::Tangent:
						{
							MUTABLE_CPUPROFILER_SCOPE(InitLODRenderData_Tangent);

							uint8* TangentData = reinterpret_cast<uint8*>(LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.GetTangentData());
							const int32 TangentStride = LODResource.StaticVertexBuffers.StaticMeshVertexBuffer.GetTangentSize() / NumVertices;

							TangentData += BaseVertexIndex * TangentStride;

							EMeshBufferFormat TargetTangentFormat = SkeletalMeshConversionInfo.bUseHighPrecisionTangentBasis ? EMeshBufferFormat::None : EMeshBufferFormat::PackedDirS8;

							check(!SkeletalMeshConversionInfo.bUseHighPrecisionTangentBasis); // Conversion to high precision Tangents is not supported

							if (SourceBuffer && SourceBuffer->Channels.Num() == 2)
							{
								if (TargetTangentFormat == SourceBuffer->Channels[0].Format)
								{
									check((BaseVertexIndex + NumVerticesSource) * (int32)SourceBuffer->ElementSize <= SkeletalMeshConversionInfo.NumVertices * TangentStride);
									check(SourceBuffer->ElementSize == TangentStride);

									FMemory::Memcpy(TangentData, SourceBuffer->Data.GetData(), NumVerticesSource * TangentStride);
								}
								else
								{
									unimplemented();
								}
							}
							else if (NumVerticesSource > 0)
							{
								check(false)
							}

							break;
						}
						case EBaseMeshBufferType::Color:
						{
							MUTABLE_CPUPROFILER_SCOPE(InitLODRenderData_Color);

							uint8* ColorData = reinterpret_cast<uint8*>(LODResource.StaticVertexBuffers.ColorVertexBuffer.GetVertexData());
							const int32 ColorStride = LODResource.StaticVertexBuffers.ColorVertexBuffer.GetStride();

							ColorData += BaseVertexIndex * ColorStride;

							check(SkeletalMeshConversionInfo.bHasVertexColors);

							if (SourceBuffer && SkeletalMeshConversionInfo.bHasVertexColors)
							{
								check((BaseVertexIndex + NumVerticesSource) * (int32)SourceBuffer->ElementSize <= NumVertices * ColorStride);
								check(SourceBuffer->ElementSize == ColorStride);

								FMemory::Memcpy(ColorData, SourceBuffer->Data.GetData(), NumVerticesSource * ColorStride);
							}
							else
							{
								FMemory::Memset(ColorData, 255, NumVerticesSource * ColorStride);
							}

							break;
						}
						case EBaseMeshBufferType::Skinning:
						{
							MUTABLE_CPUPROFILER_SCOPE(InitLODRenderData_Skinning);
							FSkinWeightDataVertexBuffer* SkinWeightBuffer = LODResource.SkinWeightVertexBuffer.GetDataVertexBuffer();

							uint8* SkinningData = SkinWeightBuffer->GetWeightData();
							const uint32 SkinningDataStride = SkinWeightBuffer->GetBoneIndexAndWeightByteSize() * SkinWeightBuffer->GetMaxBoneInfluences();

							SkinningData += BaseVertexIndex * SkinningDataStride;

							if (SourceBuffer && SourceBuffer->Channels.Num() == 2)
							{
								const int32 NumBoneInfluencesSource = SourceBuffer->Channels[0].ComponentCount;
								EMeshBufferFormat BoneIndexFormatSource = SourceBuffer->Channels[0].Format;
								EMeshBufferFormat BoneWeightFormatSource = SourceBuffer->Channels[1].Format;

								EMeshBufferFormat BoneIndexFormat = SkeletalMeshConversionInfo.bUse16BitBoneIndex ? EMeshBufferFormat::UInt16 : EMeshBufferFormat::UInt8;
								EMeshBufferFormat BoneWeightFormat = SkeletalMeshConversionInfo.bUse16BitBoneWeight ? EMeshBufferFormat::NUInt16 : EMeshBufferFormat::NUInt8;

								const uint8* SourceData = SourceBuffer->Data.GetData();

								if (TempSkinWeights.IsEmpty())
								{
									CopySkinWeights(
										SkinningData, SkeletalMeshConversionInfo.NumBoneInfluences, BoneIndexFormat, BoneWeightFormat,
										SourceData, NumBoneInfluencesSource, BoneIndexFormatSource, BoneWeightFormatSource,
										NumVerticesSource);
								}
								else // TODO: Add engine API to optimize initialization when using UnlimitedBoneInfluences.
								{
									check(NumBoneInfluencesSource <= MAX_TOTAL_INFLUENCES);
									check(BaseVertexIndex + NumVerticesSource <= TempSkinWeights.Num());

									const uint32 BoneIndexSizeSource = GetMeshFormatData(BoneIndexFormatSource).SizeInBytes;
									const uint32 BoneWeightSizeSource = GetMeshFormatData(BoneWeightFormatSource).SizeInBytes;

									TArrayView<FSkinWeightInfo> LocalSkinWeights(&TempSkinWeights[BaseVertexIndex], NumVerticesSource);

									for (int32 VertexIndex = 0; VertexIndex < NumVerticesSource; ++VertexIndex)
									{
										FSkinWeightInfo& SkinWeightInfo = LocalSkinWeights[VertexIndex];

										// Bone indices
										if (BoneIndexSizeSource == sizeof(FBoneIndexType))
										{
											FMemory::Memcpy(&SkinWeightInfo.InfluenceBones[0], SourceData, NumBoneInfluencesSource * BoneIndexSizeSource);
											SourceData += NumBoneInfluencesSource * BoneIndexSizeSource;
										}
										else
										{
											for (int32 InfluenceIndex = 0; InfluenceIndex < NumBoneInfluencesSource; ++InfluenceIndex)
											{
												SkinWeightInfo.InfluenceBones[InfluenceIndex] = static_cast<FBoneIndexType>(*SourceData);
												SourceData += BoneIndexSizeSource;
											}
										}

										// Weights
										if (BoneWeightSizeSource == sizeof(uint16))
										{
											FMemory::Memcpy(&SkinWeightInfo.InfluenceWeights[0], SourceData, NumBoneInfluencesSource * BoneWeightSizeSource);
											SourceData += NumBoneInfluencesSource * BoneWeightSizeSource;
										}
										else
										{
											for (int32 InfluenceIndex = 0; InfluenceIndex < NumBoneInfluencesSource; ++InfluenceIndex)
											{
												const uint16 SourceWeight = *SourceData;
												SkinWeightInfo.InfluenceWeights[InfluenceIndex] = static_cast<uint16>((SourceWeight << 8) | SourceWeight);
												SourceData += BoneWeightSizeSource;
											}
										}
									}
								}
							}
							else if (NumVerticesSource > 0)
							{
								FMemory::Memzero(SkinningData, NumVerticesSource * SkinningDataStride);
								check(false);
							}

							break;
						}

						default: check(false);
						}
					}
				});

			// Rebuild Skinning when using unlimited bone influences.
			if (bIsVariableBonesPerVertex)
			{
				// There's a high performance cost when using unlimited bone weights.
				MUTABLE_CPUPROFILER_SCOPE(IsVariableBonesPerVertex);

				// The assignment operator actually optimizes the DataVertexBuffer
				LODResource.SkinWeightVertexBuffer = TempSkinWeights;
			}
		}

		// Mesh morphs
		//-------------------
		{
			MUTABLE_CPUPROFILER_SCOPE(MergeLODMeshes_Morphs);

			using namespace UE::MorphTargetVertexCodec;

			constexpr EMorphUsageFlags UsageFilter = EMorphUsageFlags::RealTime;

			const int32 NumMorphs = SkeletalMeshConversionInfo.MorphNames.Num();

			FMeshMorph ResultMorph;

			// Compute memory requirements.	
			ResultMorph.Names.Reserve(NumMorphs);
			ResultMorph.Names.Append(SkeletalMeshConversionInfo.MorphNames);

			ResultMorph.MinimumValuePerMorph.SetNumUninitialized(NumMorphs);
			ResultMorph.MaximumValuePerMorph.SetNumUninitialized(NumMorphs);
			ResultMorph.BatchesPerMorph.SetNumZeroed(NumMorphs);
			ResultMorph.BatchStartOffsetPerMorph.SetNum(NumMorphs);
			ResultMorph.SurfacesInUsePerMorph.SetNum(NumMorphs);
			ResultMorph.UsageFlagsPerMorph.Init(EMorphUsageFlags::None, NumMorphs);

			ResultMorph.NumTotalBatches = 0;

			uint32 MergedDataBufferSizeInDwords = 0;
			float PositionPrecision = 0.0f;
			float TangentZPrecision = 0.0f;

			TArray<uint16> MorphIndicesToConvert;
			MorphIndicesToConvert.Reserve(NumMorphs);

			TArray<uint32> MergedNumVerticesPerMorph;
			MergedNumVerticesPerMorph.SetNumZeroed(NumMorphs);

#if !WITH_EDITOR
			TArray<uint32> MergedPackedDeltaDataInDwords;
			MergedPackedDeltaDataInDwords.SetNumZeroed(NumMorphs);
			int32 NumCopyUnits = 0;
#endif

			// Merge Metadata.
			for (int32 MorphIndex = 0; MorphIndex < NumMorphs; ++MorphIndex)
			{
				const TArray<FSkeletalMeshConversionInfo::FSourceMorphInfo>& MorphInfos = SkeletalMeshConversionInfo.MorphNameToMorphData[MorphIndex];

				ResultMorph.SurfacesInUsePerMorph[MorphIndex].Reserve(MorphInfos.Num());
				ResultMorph.MaximumValuePerMorph[MorphIndex] = FVector4f(FLT_MIN, FLT_MIN, FLT_MIN, FLT_MIN);
				ResultMorph.MinimumValuePerMorph[MorphIndex] = FVector4f(FLT_MAX, FLT_MAX, FLT_MAX, FLT_MAX);

				for (const FSkeletalMeshConversionInfo::FSourceMorphInfo& MorphInfo : MorphInfos)
				{
					const FMesh* Mesh = LOD->Meshes[MorphInfo.MeshIndex].Get();
					if (!Mesh || !Mesh->Morph.UsageFlagsPerMorph.IsValidIndex(MorphInfo.MorphIndex))
					{
						check(false);
						continue;
					}

					const int32 SourceMorphIndex = MorphInfo.MorphIndex;

					if (EnumHasAnyFlags(Mesh->Morph.UsageFlagsPerMorph[MorphInfo.MorphIndex], UsageFilter))
					{
						ResultMorph.SurfacesInUsePerMorph[MorphIndex].Add(MorphInfo.MeshIndex);
						EnumAddFlags(ResultMorph.UsageFlagsPerMorph[MorphIndex], Mesh->Morph.UsageFlagsPerMorph[SourceMorphIndex]);

						const int32 SourceNumBatches = Mesh->Morph.BatchesPerMorph[SourceMorphIndex];
						ResultMorph.BatchesPerMorph[MorphIndex] += SourceNumBatches;

						const FVector4f& SourceMaxValue = Mesh->Morph.MaximumValuePerMorph[SourceMorphIndex];
						const FVector4f& SourceMinValue = Mesh->Morph.MinimumValuePerMorph[SourceMorphIndex];

						ResultMorph.MaximumValuePerMorph[MorphIndex] =
							SourceMaxValue.ComponentMax(ResultMorph.MaximumValuePerMorph[MorphIndex]);

						ResultMorph.MinimumValuePerMorph[MorphIndex] =
							SourceMinValue.ComponentMin(ResultMorph.MinimumValuePerMorph[MorphIndex]);

						if (Mesh->MorphDataBuffer.Num())
						{
							const uint32 SourceMorphHeadersSize = NumBatchHeaderDwords * SourceNumBatches;

							TConstArrayView<uint32> SourceHeadersDataView(
								Mesh->MorphDataBuffer.GetData() + Mesh->Morph.BatchStartOffsetPerMorph[SourceMorphIndex] * NumBatchHeaderDwords,
								SourceMorphHeadersSize);

#if WITH_EDITOR
							MergedNumVerticesPerMorph[MorphIndex] += CalculateMorphNumVertices(SourceHeadersDataView);
#else
							uint32 SourceMorphDataOffsetInDwords = 0;
							uint32 SourceMorphDataSizeInDwords = 0;
							OpMeshMergeMorphsInternal::GetMorphDataOffsetAndSize(SourceHeadersDataView, SourceMorphDataOffsetInDwords, SourceMorphDataSizeInDwords);

							MergedPackedDeltaDataInDwords[MorphIndex] += SourceMorphDataSizeInDwords;

							++NumCopyUnits;
#endif
						}
					}

					PositionPrecision = Mesh->Morph.PositionPrecision;
					TangentZPrecision = Mesh->Morph.TangentZPrecision;
				}

				if (ResultMorph.BatchesPerMorph[MorphIndex] > 0)
				{
					MorphIndicesToConvert.Add(MorphIndex);
				}
			}

			ResultMorph.PositionPrecision = PositionPrecision;
			ResultMorph.TangentZPrecision = TangentZPrecision;

			const int32 NumMorphToConvert = MorphIndicesToConvert.Num();

			TArray<int32> MorphToMorphTarget;
			MorphToMorphTarget.SetNumUninitialized(NumMorphToConvert);

			TArray<TObjectPtr<UMorphTarget>>& MorphTargets = OutSkeletalMesh.GetMorphTargets();


			bool bCreateMorphObjects = false;
			for (int32 MorphIndex = 0; MorphIndex < NumMorphToConvert; ++MorphIndex)
			{
				const FName MorphName = SkeletalMeshConversionInfo.MorphNames[MorphIndicesToConvert[MorphIndex]];

				int32 TargetIndex = INDEX_NONE;
				for (int32 MorphTargetIndex = 0; MorphTargetIndex < MorphTargets.Num(); ++MorphTargetIndex)
				{
					if (MorphTargets[MorphTargetIndex] && MorphTargets[MorphTargetIndex]->GetFName() == MorphName)
					{
						TargetIndex = MorphTargetIndex;
						break;
					}
				}

				MorphToMorphTarget[MorphIndex] = TargetIndex;
				bCreateMorphObjects |= TargetIndex == INDEX_NONE;
			}

			// Create UMorphTargets
			if (!bIsStreaming)
			{
				if (bCreateMorphObjects)
				{
					MorphTargets.Reserve(FMath::Max(NumMorphToConvert, MorphTargets.Num()));

					FGCScopeGuard Guard;
					for (int32 MorphIndex = 0; MorphIndex < NumMorphToConvert; ++MorphIndex)
					{
						if (MorphToMorphTarget[MorphIndex] == INDEX_NONE)
						{
							const FName MorphName = SkeletalMeshConversionInfo.MorphNames[MorphIndicesToConvert[MorphIndex]];

							UMorphTarget* NewMorphTarget = NewObject<UMorphTarget>(&OutSkeletalMesh, MorphName);
							MorphToMorphTarget[MorphIndex] = MorphTargets.Add(NewMorphTarget);
						}
					}
				}

				// Set up morphs 
				for (TObjectPtr<UMorphTarget>& MorphTarget : MorphTargets)
				{
					ensure(MorphTarget);

					if (MorphTarget && !MorphTarget->BaseSkelMesh)
					{
						MorphTarget->BaseSkelMesh = &OutSkeletalMesh;
						MorphTarget->GetMorphLODModels().SetNum(NumLODs);
#if !WITH_EDITOR
						// Allocate compressed LODModels storage. This will be filled by the streaming LOD update if CPU Morphs are needed. 
						MorphTarget->GetCompressedLODModels().SetNum(NumLODs);
#endif
					}
				}
			}
			else
			{
				check(bCreateMorphObjects == false);
			}


			if (NumMorphToConvert > 0)
			{
				const int32 NumMorphTargets = MorphTargets.Num();

#if WITH_EDITOR
				TArray<FMorphTargetLODModel*> MorphsToInit;
				MorphsToInit.Init(nullptr, NumMorphTargets);
#else
				TArray<FMorphTargetCompressedLODModel*> CompressedMorphsToInit;
				CompressedMorphsToInit.Init(nullptr, NumMorphTargets);

				TArray<FVector4f> MorphTargetMinimumValues;
				TArray<FVector4f> MorphTargetMaximumValues;

				MorphTargetMinimumValues.SetNum(NumMorphTargets);
				MorphTargetMaximumValues.SetNum(NumMorphTargets);

				TArray<FCopyUnit> CopyUnits;
				CopyUnits.Reserve(NumCopyUnits);
#endif

				for (int32 MorphIndex = 0; MorphIndex < NumMorphToConvert; ++MorphIndex)
				{
					const int32 MorphIndexToConvert = MorphIndicesToConvert[MorphIndex];
					const int32 MorphTargetIndex = MorphToMorphTarget[MorphIndex];

					if (!MorphTargets.IsValidIndex(MorphTargetIndex) || !MorphTargets[MorphTargetIndex])
					{
						check(false);
						continue;
					}

					TObjectPtr<UMorphTarget>& MorphTarget = MorphTargets[MorphTargetIndex];

					check(MorphTarget->GetMorphLODModels().IsValidIndex(LODIndex));
					FMorphTargetLODModel& MorphLODModel = MorphTarget->GetMorphLODModels()[LODIndex];

#if WITH_EDITOR
					MorphLODModel.NumVertices = MergedNumVerticesPerMorph[MorphIndexToConvert];
#else
					MorphLODModel.NumVertices = bIsStreaming ? 1 : MergedNumVerticesPerMorph[MorphIndexToConvert];
#endif

					MorphLODModel.SectionIndices = ResultMorph.SurfacesInUsePerMorph[MorphIndexToConvert];

					// Remap sections
					for (int32& SectionIndex : MorphLODModel.SectionIndices)
					{
						SectionIndex = RenderToMutableMeshIndexMap.Find(SectionIndex);
						check(SectionIndex != INDEX_NONE);
					}

					if (!SkeletalMeshConversionInfo.bIsDescriptor)
					{
#if !WITH_EDITOR
						check(MorphTarget->GetCompressedLODModels().IsValidIndex(LODIndex));
						FMorphTargetCompressedLODModel& CompressedMorph = MorphTarget->GetCompressedLODModels()[LODIndex];
						CompressedMorphsToInit[MorphTargetIndex] = &CompressedMorph;

						MorphTargetMinimumValues[MorphTargetIndex] = ResultMorph.MinimumValuePerMorph[MorphIndexToConvert];
						MorphTargetMaximumValues[MorphTargetIndex] = ResultMorph.MaximumValuePerMorph[MorphIndexToConvert];

						const uint32 MorphNumBatches = ResultMorph.BatchesPerMorph[MorphIndexToConvert];
						const uint32 MorphDeltaDataInDWords = MergedPackedDeltaDataInDwords[MorphIndexToConvert];

						CompressedMorph.PackedDeltaHeaders.SetNumUninitialized(MorphNumBatches);
						CompressedMorph.PackedDeltaData.SetNumUninitialized(MorphDeltaDataInDWords);
						
						CompressedMorph.PositionPrecision = PositionPrecision;
						CompressedMorph.TangentPrecision = TangentZPrecision;

						uint32 BatchHeaderOffsetInDwords = NumBatchHeaderDwords * MorphNumBatches;
						int32 BatchOffset = 0;

						uint32 DeltaDataOffsetInDwords = 0;

						// Copy headers and prepare the CopyUnits.
						const TArray<FSkeletalMeshConversionInfo::FSourceMorphInfo>& MorphInfos = SkeletalMeshConversionInfo.MorphNameToMorphData[MorphIndexToConvert];
						for (const FSkeletalMeshConversionInfo::FSourceMorphInfo& MorphInfo : MorphInfos)
						{
							const FMesh* Mesh = LOD->Meshes[MorphInfo.MeshIndex].Get();

							if (!Mesh || !EnumHasAnyFlags(Mesh->Morph.UsageFlagsPerMorph[MorphInfo.MorphIndex], UsageFilter) || !Mesh->MorphDataBuffer.Num())
							{
								continue;
							}

							const int32 VertexIndexOffset = SkeletalMeshConversionInfo.VertexOffsetPerMesh[MorphInfo.MeshIndex];

							const int32 SourceMorphIndex = MorphInfo.MorphIndex;
							const int32 SourceNumBatches = Mesh->Morph.BatchesPerMorph[SourceMorphIndex];
							const uint32 SourceMorphHeadersSize = NumBatchHeaderDwords * SourceNumBatches;

							// Prepare the data to copy
							{
								uint32 SourceMorphDataOffsetInDwords = 0;
								uint32 SourceMorphDataSizeInDwords = 0;

								TConstArrayView<uint32> SourceHeadersDataView(
									Mesh->MorphDataBuffer.GetData() + Mesh->Morph.BatchStartOffsetPerMorph[SourceMorphIndex] * NumBatchHeaderDwords,
									SourceMorphHeadersSize);

								OpMeshMergeMorphsInternal::GetMorphDataOffsetAndSize(SourceHeadersDataView, SourceMorphDataOffsetInDwords, SourceMorphDataSizeInDwords);

								FCopyUnit& CopyUnit = CopyUnits.AddDefaulted_GetRef();
								CopyUnit.Source = reinterpret_cast<const uint8*>(Mesh->MorphDataBuffer.GetData()) + SourceMorphDataOffsetInDwords * sizeof(uint32);
								CopyUnit.Dest = reinterpret_cast<uint8*>(CompressedMorph.PackedDeltaData.GetData()) + DeltaDataOffsetInDwords * sizeof(uint32);
								CopyUnit.DataSize = SourceMorphDataSizeInDwords * sizeof(uint32);
							}

							// Fix and copy headers
							int32 SourceBatchOffset = Mesh->Morph.BatchStartOffsetPerMorph[SourceMorphIndex];
							for (int32 SourceBatchIndex = 0; SourceBatchIndex < SourceNumBatches; ++SourceBatchIndex)
							{
								TConstArrayView<uint32> SourceHeadersDataView(
									Mesh->MorphDataBuffer.GetData() + SourceBatchOffset * NumBatchHeaderDwords,
									NumBatchHeaderDwords);

								FDeltaBatchHeader& BatchHeader = CompressedMorph.PackedDeltaHeaders[BatchOffset];
								ReadHeader(BatchHeader, SourceHeadersDataView);

								BatchHeader.DataOffset = DeltaDataOffsetInDwords * sizeof(uint32);
								BatchHeader.IndexMin += VertexIndexOffset;

								const int32 NumBatchDwords = CalculateBatchDwords(BatchHeader);
								DeltaDataOffsetInDwords += NumBatchDwords;

								++SourceBatchOffset;
								++BatchOffset;
							}
						}

						check(DeltaDataOffsetInDwords == MorphDeltaDataInDWords);
#else
						MorphsToInit[MorphTargetIndex] = &MorphLODModel;
						MorphLODModel.Vertices.SetNumUninitialized(MorphLODModel.NumVertices);

						TArray<FQuantizedDelta, TInlineAllocator<UE::MorphTargetVertexCodec::BatchSize>> QuantizedDeltas;

						int32 MorphVertexIndex = 0;
						const TArray<FSkeletalMeshConversionInfo::FSourceMorphInfo>& MorphInfos = SkeletalMeshConversionInfo.MorphNameToMorphData[MorphIndexToConvert];
						for (const FSkeletalMeshConversionInfo::FSourceMorphInfo& MorphInfo : MorphInfos)
						{
							const FMesh* Mesh = LOD->Meshes[MorphInfo.MeshIndex].Get();

							if (!Mesh || !EnumHasAnyFlags(Mesh->Morph.UsageFlagsPerMorph[MorphInfo.MorphIndex], UsageFilter) || !Mesh->MorphDataBuffer.Num())
							{
								continue;
							}

							const int32 SourceMorphIndex = MorphInfo.MorphIndex;
							const int32 SourceNumBatches = Mesh->Morph.BatchesPerMorph[SourceMorphIndex];
							const uint32 SourceMorphHeadersSize = NumBatchHeaderDwords * SourceNumBatches;

							TConstArrayView<uint32> MorphDataBufferView = Mesh->MorphDataBuffer;

							int32 SourceBatchOffset = Mesh->Morph.BatchStartOffsetPerMorph[SourceMorphIndex];
							for (int32 SourceBatchIndex = 0; SourceBatchIndex < SourceNumBatches; ++SourceBatchIndex)
							{
								check((SourceBatchOffset + SourceBatchIndex) * NumBatchHeaderDwords + NumBatchHeaderDwords <= (uint32)MorphDataBufferView.Num());
								TConstArrayView<uint32> SourceHeadersDataView(
									Mesh->MorphDataBuffer.GetData() + SourceBatchOffset * NumBatchHeaderDwords,
									NumBatchHeaderDwords);

								FDeltaBatchHeader BatchHeader;
								ReadHeader(BatchHeader, SourceHeadersDataView);

								if (BatchHeader.NumElements == 0)
								{
									continue;
								}

								QuantizedDeltas.SetNumUninitialized(BatchHeader.NumElements, EAllowShrinking::No);

								const uint32 BatchSizeInDwords = CalculateBatchDwords(BatchHeader);

								check(BatchHeader.DataOffset / sizeof(uint32) + BatchSizeInDwords <= (uint32)MorphDataBufferView.Num());
								TConstArrayView<uint32> Data(
									MorphDataBufferView.GetData() + (BatchHeader.DataOffset / sizeof(uint32)),
									BatchSizeInDwords);

								ReadQuantizedDeltas(QuantizedDeltas, BatchHeader, Data);
								for (FQuantizedDelta& QuantizedDelta : QuantizedDeltas)
								{
									FMorphTargetDelta& Delta = MorphLODModel.Vertices[MorphVertexIndex++];
									DequantizeDelta(Delta, BatchHeader.bTangents, QuantizedDelta, PositionPrecision, TangentZPrecision);
								}
							}
						}
						check(MorphVertexIndex == MorphLODModel.NumVertices);
#endif
					}
				}

				if (!SkeletalMeshConversionInfo.bIsDescriptor)
				{
#if !WITH_EDITOR
					constexpr int32 NumBatchCopyUnits = 4;
					const int32 NumBatches = FMath::DivideAndRoundUp(NumCopyUnits, NumBatchCopyUnits);

					ParallelExecutionUtils::InvokeBatchParallelFor(NumBatches,
						[
							CopyUnits = TConstArrayView<FCopyUnit>(CopyUnits), NumCopyUnits, NumBatchCopyUnits
						](int32 BatchId)
						{
							const int32 CopyUnitIndexBegin = BatchId * NumBatchCopyUnits;
							const int32 CopyUnitIndexEnd = FMath::Min(CopyUnitIndexBegin + NumBatchCopyUnits, NumCopyUnits);

							for (int32 CopyUnitIndex = CopyUnitIndexBegin; CopyUnitIndex < CopyUnitIndexEnd; ++CopyUnitIndex)
							{
								FMemory::Memcpy(CopyUnits[CopyUnitIndex].Dest, CopyUnits[CopyUnitIndex].Source, CopyUnits[CopyUnitIndex].DataSize);
							}
						});

							LODResource.MorphTargetVertexInfoBuffers.InitMorphResourcesStreaming(GMaxRHIShaderPlatform, CompressedMorphsToInit, MorphTargetMinimumValues, MorphTargetMaximumValues);
#else
					const int32 NumVertices = SkeletalMeshConversionInfo.NumVertices;
					const float ErrorTolerance = OutSkeletalMesh.GetLODInfo(LODIndex)->MorphTargetPositionErrorTolerance;

					const TBitArray UsesBuiltinMorphTargetCompression(true, NumLODs);
					LODResource.MorphTargetVertexInfoBuffers.InitMorphResourcesStreaming(GMaxRHIShaderPlatform, LODResource.RenderSections, MorphsToInit, NumVertices, ErrorTolerance);
#endif

#if !WITH_EDITOR
					// Strip CPU Data if not required
					bool bStripCPUMorphTargets = FMorphTargetVertexInfoBuffers::IsPlatformShaderSupported(GMaxRHIShaderPlatform);
					if (bStripCPUMorphTargets)
					{
						for (TObjectPtr<UMorphTarget>& MorphTarget : MorphTargets)
						{
							if (MorphTarget)
							{
								check(MorphTarget->GetCompressedLODModels().IsValidIndex(LODIndex));
								MorphTarget->GetCompressedLODModels()[LODIndex] = {};
							}
						}
					}
#endif
				}
			}

		}

		// Clothing
		{
			if (SkeletalMeshConversionInfo.NumMeshToMeshVertexData > 0 || LODResource.ClothVertexBuffer.GetNumVertices() > 0)
			{
				TArray<FMeshToMeshVertData> ClothData;
				ClothData.Reserve(SkeletalMeshConversionInfo.NumMeshToMeshVertexData);

				const int32 NumRenderSections = LODResource.RenderSections.Num();

				TArray<FClothBufferIndexMapping> Mappings;
				Mappings.SetNumZeroed(NumRenderSections);

				const TArray<FClothBufferIndexMapping>& PrevMapping = LODResource.ClothVertexBuffer.GetClothIndexMapping();
				bool bClothLayoutChanged = false;

				uint32 VertexOffset = 0;
				for (int32 SectionIndex = 0; SectionIndex < NumRenderSections; ++SectionIndex)
				{
					int32 MeshIndex = RenderToMutableMeshIndexMap[SectionIndex];
					
					bool bSectionHasClothData = false;
					if (LOD->Meshes.IsValidIndex(MeshIndex) && LOD->Meshes[MeshIndex]
						&& LOD->Meshes[MeshIndex]->ClothSections.IsValidIndex(0))
					{
						const UE::Mutable::Private::FCloth& Cloth = LOD->Meshes[MeshIndex]->ClothSections[0];
						const uint32 BaseVertexIndex = LODResource.RenderSections[SectionIndex].BaseVertexIndex;

						FClothBufferIndexMapping& Mapping = Mappings[SectionIndex];

						const int32 NumClothVertices = Cloth.Data.Num();
						if (Cloth.IsValid() && NumClothVertices)
						{
							ClothData.Append(Cloth.Data);

							Mapping.BaseVertexIndex = BaseVertexIndex;
							Mapping.MappingOffset = VertexOffset;
							Mapping.LODBiasStride = NumClothVertices;

							VertexOffset += NumClothVertices;

							// Cloth hack. This data should not be used.
							FSkelMeshRenderSection& RenderSection = LODResource.RenderSections[SectionIndex];

							bClothLayoutChanged |= !RenderSection.ClothMappingDataLODs.IsValidIndex(0) 
									|| RenderSection.ClothMappingDataLODs[0].Num() != NumClothVertices;

							RenderSection.ClothMappingDataLODs.SetNum(1, EAllowShrinking::No);
							RenderSection.ClothMappingDataLODs[0].SetNum(NumClothVertices, EAllowShrinking::No);
							FMemory::Memcpy(&RenderSection.ClothMappingDataLODs[0][0], Cloth.Data.GetData(), NumClothVertices * sizeof(FMeshToMeshVertData));

							bSectionHasClothData = true;
						}
					}

					// The initial generation leaves placeholder data in ClothMappingDataLODs sized to an upper
					// bound, so a section that resolves to no cloth here must stop advertising clothing data.
					if (!bSectionHasClothData)
					{
						FSkelMeshRenderSection& RenderSection = LODResource.RenderSections[SectionIndex];
						bClothLayoutChanged |= !RenderSection.ClothMappingDataLODs.IsEmpty();
						RenderSection.ClothMappingDataLODs.Reset();
					}
				}

				bool bSameMapping = false;
				if (PrevMapping.Num() == Mappings.Num())
				{	
					static_assert(std::has_unique_object_representations_v<FClothBufferIndexMapping>, "FClothBufferIndexMapping can not be compared with Memcmp. Add a equal operator and loop to fix.");
					bSameMapping = FMemory::Memcmp(PrevMapping.GetData(), Mappings.GetData(), Mappings.Num()*sizeof(FClothBufferIndexMapping)) == 0;
				}

				bClothLayoutChanged |= !bSameMapping;
				
				bOutMarkRenderStateDirty |= bClothLayoutChanged;
				
				LODResource.ClothVertexBuffer.Init(ClothData, Mappings);
			}
		}


		// Skin Weight Profiles
		InitSkinWeightProfiles(OutSkeletalMesh, LODResource, *LOD.Get(), LODIndex, SkeletalMeshConversionInfo.NumBoneInfluences, SkeletalMeshConversionInfo.bUse16BitBoneIndex, SkeletalMeshConversionInfo.bUse16BitBoneWeight, SkeletalMeshConversionInfo.bIsDescriptor);

		// Half edges. Data left from a previous stream in may not match the new buffers. Uploaded with the rest of the buffers.
		LODResource.HalfEdgeBuffer.CleanUp();
		if (!SkeletalMeshConversionInfo.bIsDescriptor && ShouldBuildHalfEdgeBuffer(Algo::AnyOf(LODResource.RenderSections, &FSkelMeshRenderSection::bRecomputeTangent)))
		{
			if (TOptional<FHalfEdgeData> HalfEdgeData = BuildHalfEdgeData(LODResource, LOD->Meshes, RenderToMutableMeshIndexMap))
			{
				InitHalfEdgeBuffer(LODResource, MoveTemp(*HalfEdgeData));
			}
		}

		UpdateSkeletalMeshLODRenderDataBuffersSize(LODResource);

		return true;
	}



	void GatherMergedSkinWeightProfilesMetadata(TConstArrayView<TManagedPtr<const FMesh>> Meshes,
		TArray<FSkinWeightProfile>& ProfilesWithMetadata, TArray<TArray<const FSkinWeightProfile*>>& SourceProfilesPerProfile)
	{
		ProfilesWithMetadata.Reset(8);
		SourceProfilesPerProfile.Reset(8);

		TArray<FName, TInlineAllocator<8>> ProfileNames;

		// Iterate all meshes to find the final list of merged SkinWeightProfiles.
		// Fill the metadata of the merged profiles and collect the source profiles contributing to each one. 
		const int32 NumMeshes = Meshes.Num();
		for (int32 MeshIndex = 0; MeshIndex < NumMeshes; ++MeshIndex)
		{
			const TManagedPtr<const FMesh>& Mesh = Meshes[MeshIndex];
			if (!Mesh || Mesh->SkinWeightProfiles.IsEmpty())
			{
				continue;
			}

			// Descriptor meshes only have the metadata of the profiles, so an empty profile is still present.
			const bool bIsDescriptor = Mesh->GetVertexBuffers().IsDescriptor();

			for (const FSkinWeightProfile& SourceProfile : Mesh->SkinWeightProfiles)
			{
				if (!bIsDescriptor && SourceProfile.VertexIndexToInfluenceOffset.IsEmpty())
				{
					continue;
				}

				int32 ProfileIndex = ProfileNames.Find(SourceProfile.Name);
				if (ProfileIndex == INDEX_NONE)
				{
					ProfileIndex = ProfileNames.Add(SourceProfile.Name);

					ProfilesWithMetadata.AddDefaulted();
					SourceProfilesPerProfile.AddDefaulted();

					// SourceProfilesPerProfile must match the number of meshes. Init to nullptr. 
					SourceProfilesPerProfile[ProfileIndex].Init(nullptr, Meshes.Num());
				}

				FSkinWeightProfile& Profile = ProfilesWithMetadata[ProfileIndex];
				Profile.Name = SourceProfile.Name;

				if (SourceProfile.bDefaultProfile)
				{
					if (Profile.bDefaultProfile)
					{
						Profile.DefaultProfileFromLODIndex = FMath::Min(Profile.DefaultProfileFromLODIndex, SourceProfile.DefaultProfileFromLODIndex);
					}
					else
					{
					Profile.bDefaultProfile = true;
						Profile.DefaultProfileFromLODIndex = SourceProfile.DefaultProfileFromLODIndex;
					}
				}

				Profile.NumBoneInfluences = FMath::Max(Profile.NumBoneInfluences, SourceProfile.NumBoneInfluences);
				Profile.bUse16BitBoneIndex = Profile.bUse16BitBoneIndex || SourceProfile.bUse16BitBoneIndex;
				Profile.bUse16BitBoneWeight = Profile.bUse16BitBoneWeight || SourceProfile.bUse16BitBoneWeight;

				SourceProfilesPerProfile[ProfileIndex][MeshIndex] = &SourceProfile;
			}
		}
	}

	struct FSkinWeightProfileView
	{
		FName Name;

		uint8 NumBoneInfluences = 0;
		bool bUse16BitBoneIndex = false;
		bool bUse16BitBoneWeight = false;

		TArray<uint8>* BoneIDs = nullptr;
		TArray<uint8>* BoneWeights = nullptr;

		// Mutable uses an array and the SkeletalMesh a map
		TMap<uint32, uint32>* VertexIndexToInfluenceOffsetMap = nullptr;
		TArray<FSkinWeightProfile::FVertexInfo>* VertexIndexToInfluenceOffset = nullptr;
	};

	void MergeSkinWeightProfiles(FSkinWeightProfileView& Result, TConstArrayView<const FSkinWeightProfile*> SourceProfiles, TConstArrayView<int32> NumVerticesPerMesh)
	{
		uint32 NumWeights = 0;
		uint32 NumVertexIndexToInfluenceOffsets = 0;

		check(Result.BoneIDs);
		check(Result.BoneWeights);
		check(Result.VertexIndexToInfluenceOffset || Result.VertexIndexToInfluenceOffsetMap);
		check(SourceProfiles.Num() == NumVerticesPerMesh.Num());

		// Accumulate the number of weights/influences and vertex infos to allocate.
		for (const FSkinWeightProfile* SourceProfile : SourceProfiles)
		{
			if (!SourceProfile)
			{
				continue;
			}

			if (SourceProfile->NumBoneInfluences == 0)
			{
				check(false);
				continue;
			}

			check(Result.Name == SourceProfile->Name);

			const int32 BoneIndexSize = SourceProfile->bUse16BitBoneIndex ? sizeof(uint16) : sizeof(uint8);
			NumWeights += SourceProfile->BoneIDs.Num() / (SourceProfile->NumBoneInfluences * BoneIndexSize);
			NumVertexIndexToInfluenceOffsets += SourceProfile->VertexIndexToInfluenceOffset.Num();
		}

		const uint8 NumInfluences = Result.NumBoneInfluences;
		const bool b16BitBoneIndices = Result.bUse16BitBoneIndex;
		const bool b16BitBoneWeights = Result.bUse16BitBoneWeight;

		const int32 BoneIndexByteSize = b16BitBoneIndices ? sizeof(uint16) : sizeof(uint8);
		const int32 BoneWeightByteSize = b16BitBoneWeights ? sizeof(uint16) : sizeof(uint8);

		const uint8 BoneIndicesStride = NumInfluences * BoneIndexByteSize;
		const uint8 BoneWeightsStride = NumInfluences * BoneWeightByteSize;

		Result.BoneIDs->SetNumUninitialized(NumWeights * BoneIndicesStride);
		Result.BoneWeights->SetNumUninitialized(NumWeights * BoneWeightsStride);

		int32 BoneWeightsIndex = 0;
		int32 BaseVertexOffset = 0;

		const int32 NumProfiles = SourceProfiles.Num();
		for (int32 ProfileIndex = 0; ProfileIndex < NumProfiles; ++ProfileIndex)
		{
			const FSkinWeightProfile* SourceProfile = SourceProfiles[ProfileIndex];
			if (!SourceProfile)
			{
				BaseVertexOffset += NumVerticesPerMesh[ProfileIndex];
				continue;
			}

			if (SourceProfile->NumBoneInfluences == 0)
			{
				BaseVertexOffset += NumVerticesPerMesh[ProfileIndex];
				check(false);
				continue;
			}

			// BoneIndices channel info
			const uint8 SourceBoneIndexByteSize = SourceProfile->bUse16BitBoneIndex ? 2 : 1;
			const uint8 SourceBoneIndicesStride = SourceBoneIndexByteSize * SourceProfile->NumBoneInfluences;

			// BoneWeights channel info
			const uint8 SourceBoneWeightByteSize = SourceProfile->bUse16BitBoneWeight ? 2 : 1;
			const uint8 SourceBoneWeightsStride = SourceBoneWeightByteSize * SourceProfile->NumBoneInfluences;

			check(SourceProfile->NumBoneInfluences <= NumInfluences);
			check(SourceProfile->BoneIDs.Num() + BoneWeightsIndex * BoneIndicesStride <= Result.BoneIDs->Num());
			check(SourceProfile->BoneWeights.Num() + BoneWeightsIndex * BoneWeightsStride <= Result.BoneWeights->Num());

			const int32 SourceNumBoneWeights = SourceProfile->BoneIDs.Num() / SourceBoneIndicesStride;

			// Copy Bone IDs. May add padding if source data has less influences.
			if (BoneIndexByteSize == SourceBoneIndexByteSize)
			{
				if (NumInfluences == SourceProfile->NumBoneInfluences)
				{
					FMemory::Memcpy(Result.BoneIDs->GetData() + BoneWeightsIndex * BoneIndicesStride, SourceProfile->BoneIDs.GetData(), SourceProfile->BoneIDs.Num());
				}
				else
				{
					uint8* BoneIDsData = Result.BoneIDs->GetData() + BoneWeightsIndex * BoneIndicesStride;
					const uint8* SourceBoneIDsData = SourceProfile->BoneIDs.GetData();

					for (int32 SourceWeightIndex = 0; SourceWeightIndex < SourceNumBoneWeights; ++SourceWeightIndex)
					{
						FMemory::Memzero(BoneIDsData, BoneIndicesStride);
						FMemory::Memcpy(BoneIDsData, SourceBoneIDsData, SourceBoneIndicesStride);

						BoneIDsData += BoneIndicesStride;
						SourceBoneIDsData += SourceBoneIndicesStride;
					}
				}
			}
			else
			{
				check(b16BitBoneIndices && !SourceProfile->bUse16BitBoneIndex); // Result must be the type with more bits

				uint16* TypedDestBoneIDs = reinterpret_cast<uint16*>(Result.BoneIDs->GetData() + BoneWeightsIndex * BoneIndicesStride);
				const uint8* SourceBoneIDsData = SourceProfile->BoneIDs.GetData();

				for (int32 SourceWeightIndex = 0; SourceWeightIndex < SourceNumBoneWeights; ++SourceWeightIndex)
				{
					FMemory::Memzero(TypedDestBoneIDs, BoneIndicesStride);

					for (int32 InfluenceIndex = 0; InfluenceIndex < SourceProfile->NumBoneInfluences; ++InfluenceIndex)
					{
						*(TypedDestBoneIDs + InfluenceIndex) = *(SourceBoneIDsData + InfluenceIndex);
					}

					TypedDestBoneIDs += NumInfluences;
					SourceBoneIDsData += SourceBoneIndicesStride;
				}
			}

			// Copy Bone Weights. May add padding if source data has less influences.
			if (BoneWeightByteSize == SourceBoneWeightByteSize)
			{
				if (NumInfluences == SourceProfile->NumBoneInfluences)
				{
					FMemory::Memcpy(Result.BoneWeights->GetData() + BoneWeightsIndex * BoneWeightsStride, SourceProfile->BoneWeights.GetData(), SourceProfile->BoneWeights.Num());
				}
				else
				{
					uint8* DestBoneWeights = Result.BoneWeights->GetData() + BoneWeightsIndex * BoneWeightsStride;
					const uint8* SourceBoneWeights = SourceProfile->BoneWeights.GetData();

					for (int32 SourceWeightIndex = 0; SourceWeightIndex < SourceNumBoneWeights; ++SourceWeightIndex)
					{
						FMemory::Memzero(DestBoneWeights, BoneWeightsStride);
						FMemory::Memcpy(DestBoneWeights, SourceBoneWeights, SourceBoneWeightsStride);

						DestBoneWeights += BoneWeightsStride;
						SourceBoneWeights += SourceBoneWeightsStride;
					}
				}
			}
			else
			{
				check(b16BitBoneWeights && !SourceProfile->bUse16BitBoneWeight);  // Result must be the type with more bits

				uint16* TypedDestBoneWeights = reinterpret_cast<uint16*>(Result.BoneWeights->GetData() + BoneWeightsIndex * BoneWeightsStride);
				const uint8* SourceBoneWeights = SourceProfile->BoneWeights.GetData();

				for (int32 SourceWeightIndex = 0; SourceWeightIndex < SourceNumBoneWeights; ++SourceWeightIndex)
				{
					FMemory::Memzero(TypedDestBoneWeights, BoneWeightsStride);

					for (int32 InfluenceIndex = 0; InfluenceIndex < SourceProfile->NumBoneInfluences; ++InfluenceIndex)
					{
						*(TypedDestBoneWeights + InfluenceIndex) = static_cast<uint16>(*(SourceBoneWeights + InfluenceIndex)) * 257;
					}

					TypedDestBoneWeights += NumInfluences;
					SourceBoneWeights += SourceBoneWeightsStride;
				}
			}

			// Add VertexIndex to Influence Offset 
			if (Result.VertexIndexToInfluenceOffsetMap)
			{
				Result.VertexIndexToInfluenceOffsetMap->Reserve(NumVertexIndexToInfluenceOffsets);

				for (const FSkinWeightProfile::FVertexInfo& VertexInfo : SourceProfile->VertexIndexToInfluenceOffset)
				{
					Result.VertexIndexToInfluenceOffsetMap->Add(VertexInfo.VertexIndex + BaseVertexOffset, VertexInfo.InfluenceOffset + BoneWeightsIndex);
				}
			}
			else if (Result.VertexIndexToInfluenceOffset)
			{
				Result.VertexIndexToInfluenceOffset->Reserve(NumVertexIndexToInfluenceOffsets);

				for (const FSkinWeightProfile::FVertexInfo& VertexInfo : SourceProfile->VertexIndexToInfluenceOffset)
				{
					Result.VertexIndexToInfluenceOffset->Emplace(VertexInfo.VertexIndex + BaseVertexOffset, VertexInfo.InfluenceOffset + BoneWeightsIndex);
				}
			}

			BoneWeightsIndex += SourceNumBoneWeights;
			BaseVertexOffset += NumVerticesPerMesh[ProfileIndex];
		}
	}
	
	void MeshMergeSkinWeightProfiles(FMesh& Result, const TArray<TManagedPtr<const FMesh>>& Meshes)
	{
		MUTABLE_CPUPROFILER_SCOPE(MeshMerge_SkinWeightProfiles);

		TArray<TArray<const FSkinWeightProfile*>> SourceProfilesPerProfile;
		GatherMergedSkinWeightProfilesMetadata(Meshes, Result.SkinWeightProfiles, SourceProfilesPerProfile);

		if (Result.SkinWeightProfiles.Num())
		{
			const int32 NumMeshes = Meshes.Num();
			TArray<int32> NumVerticesPerMesh;
			NumVerticesPerMesh.SetNumZeroed(NumMeshes);

			for (int32 MeshIndex = 0; MeshIndex < NumMeshes; ++MeshIndex)
			{
				const TManagedPtr<const FMesh>& Mesh = Meshes[MeshIndex];
				if (Mesh)
				{
					NumVerticesPerMesh[MeshIndex] = Mesh->GetVertexCount();
				}
			}

			ParallelExecutionUtils::InvokeBatchParallelForUnbalanced(Result.SkinWeightProfiles.Num(),
				[&Result,
				SourceProfilesPerProfile = TConstArrayView<TArray<const FSkinWeightProfile*>>(SourceProfilesPerProfile),
				NumVerticesPerMesh = TConstArrayView<int32>(NumVerticesPerMesh)](int32 Index)
				{
					FSkinWeightProfile& ResultProfile = Result.SkinWeightProfiles[Index];

					FSkinWeightProfileView SkinWeightProfileScratch;
					SkinWeightProfileScratch.Name = ResultProfile.Name;
					SkinWeightProfileScratch.NumBoneInfluences = ResultProfile.NumBoneInfluences;
					SkinWeightProfileScratch.bUse16BitBoneIndex = ResultProfile.bUse16BitBoneIndex;
					SkinWeightProfileScratch.bUse16BitBoneWeight = ResultProfile.bUse16BitBoneWeight;

					SkinWeightProfileScratch.BoneIDs = &ResultProfile.BoneIDs;
					SkinWeightProfileScratch.BoneWeights = &ResultProfile.BoneWeights;
					SkinWeightProfileScratch.VertexIndexToInfluenceOffset = &ResultProfile.VertexIndexToInfluenceOffset;

					MergeSkinWeightProfiles(SkinWeightProfileScratch, SourceProfilesPerProfile[Index], NumVerticesPerMesh);
				});
		}
	}

	void InitSkinWeightProfiles(USkeletalMesh& SkeletalMesh, FSkeletalMeshLODRenderData& LODResource, const FLOD& LOD, const int32 LODIndex, const int32 NumBoneInfluences, bool bUse16BitBoneIndex, bool bUse16BitBoneWeight, bool bIsDescriptor)
	{
		MUTABLE_CPUPROFILER_SCOPE(InitSkinWeightProfiles);

		// Gather SkinWeightProfiles
		TArray<FSkinWeightProfile> SkinWeightProfiles;
		TArray<TArray<const FSkinWeightProfile*>> SourceProfilesPerProfile;
		GatherMergedSkinWeightProfilesMetadata(LOD.Meshes, SkinWeightProfiles, SourceProfilesPerProfile);

		// Add SkinWeightProfiles to the SkeletalMesh
		const int32 NumSkinWeightProfiles = SkinWeightProfiles.Num();
		if (NumSkinWeightProfiles)
		{
			LODResource.SkinWeightProfilesData.Init(&LODResource.SkinWeightVertexBuffer);

			for (FSkinWeightProfile& SkinWeightProfile : SkinWeightProfiles)
			{
				// Override Format to match that of SkinWeightVertexBuffers
				SkinWeightProfile.NumBoneInfluences = NumBoneInfluences;
				SkinWeightProfile.bUse16BitBoneIndex = bUse16BitBoneIndex;
				SkinWeightProfile.bUse16BitBoneWeight = bUse16BitBoneWeight;

				const FName ProfileName = SkinWeightProfile.Name;

				const FSkinWeightProfileInfo* ExistingProfile = SkeletalMesh.GetSkinWeightProfiles().FindByPredicate(
					[ProfileName](const FSkinWeightProfileInfo& P) { return P.Name == ProfileName; });

				if (!ExistingProfile)
				{
					SkeletalMesh.AddSkinWeightProfile({ ProfileName, SkinWeightProfile.bDefaultProfile, SkinWeightProfile.DefaultProfileFromLODIndex });
				}
			}

			// Copy Data
			if (!bIsDescriptor)
			{
				const int32 NumMeshes = LOD.Meshes.Num();

				TArray<int32> NumVerticesPerMesh;
				NumVerticesPerMesh.SetNumZeroed(NumMeshes);

				for (int32 MeshIndex = 0; MeshIndex < NumMeshes; ++MeshIndex)
				{
					const TManagedPtr<const FMesh>& Mesh = LOD.Meshes[MeshIndex];
					if (Mesh)
					{
						NumVerticesPerMesh[MeshIndex] = Mesh->GetVertexCount();
					}
				}

				// Populate the map before retaining references, since insertions can relocate its entries.
				for (const FSkinWeightProfile& Profile : SkinWeightProfiles)
				{
					LODResource.SkinWeightProfilesData.AddOverrideData(Profile.Name);
				}

				ParallelExecutionUtils::InvokeBatchParallelForUnbalanced(NumSkinWeightProfiles,
					[&LODResource,
					SkinWeightProfiles = TConstArrayView<FSkinWeightProfile>(SkinWeightProfiles),
					SourceProfilesPerProfile = TConstArrayView<TArray<const FSkinWeightProfile*>>(SourceProfilesPerProfile),
					NumVerticesPerMesh = TConstArrayView<int32>(NumVerticesPerMesh)](int32 Index)
					{
						const FSkinWeightProfile& ProfileDescriptor = SkinWeightProfiles[Index];

						// Basic Buffer override settings
						FRuntimeSkinWeightProfileData& Override = LODResource.SkinWeightProfilesData.AddOverrideData(ProfileDescriptor.Name);
						Override.NumWeightsPerVertex = ProfileDescriptor.NumBoneInfluences;

						FSkinWeightProfileView SkinWeightProfileScratch;
						SkinWeightProfileScratch.Name = ProfileDescriptor.Name;
						SkinWeightProfileScratch.NumBoneInfluences = ProfileDescriptor.NumBoneInfluences;
						SkinWeightProfileScratch.bUse16BitBoneIndex = ProfileDescriptor.bUse16BitBoneIndex;
						SkinWeightProfileScratch.bUse16BitBoneWeight = ProfileDescriptor.bUse16BitBoneWeight;

						SkinWeightProfileScratch.BoneIDs = &Override.BoneIDs;
						SkinWeightProfileScratch.BoneWeights = &Override.BoneWeights;
						SkinWeightProfileScratch.VertexIndexToInfluenceOffsetMap = &Override.VertexIndexToInfluenceOffset;

						MergeSkinWeightProfiles(SkinWeightProfileScratch, SourceProfilesPerProfile[Index], NumVerticesPerMesh);
					});

				SkeletalMesh.SetSkinWeightProfilesData(LODIndex, LODResource.SkinWeightProfilesData);
			}
		}
	}

	static bool bBuildHalfEdgeBuffers = true;
	static FAutoConsoleVariableRef CVarBuildHalfEdgeBuffers(
		TEXT("mutable.BuildHalfEdgeBuffers"),
		bBuildHalfEdgeBuffers,
		TEXT("Build the half edge buffer of generated skeletal mesh LODs that the GPU skin cache recomputes tangents for with r.SkinCache.RecomputeTangents.Method=1."),
		ECVF_Default);

	/** r.SkinCache.RecomputeTangents: 0 recomputes no section, 1 every section, 2 the sections with bRecomputeTangent. */
	int32 GetRecomputeTangentsMode()
	{
		static const IConsoleVariable* CVarRecomputeTangents = IConsoleManager::Get().FindConsoleVariable(TEXT("r.SkinCache.RecomputeTangents"));
		return CVarRecomputeTangents ? CVarRecomputeTangents->GetInt() : 0;
	}

	bool ShouldBuildHalfEdgeBuffer(bool bAnySectionRecomputesTangents)
	{
		// TODO: Generated LODs don't support FSkeletalMeshLODInfo::SkinCacheUsage yet. When they do, LODs that don't use the
		// skin cache won't need the buffer.
		if (!bBuildHalfEdgeBuffers || !FGPUSkinCache::IsGPUSkinCacheEnabled(GMaxRHIFeatureLevel))
		{
			return false;
		}

		static const IConsoleVariable* CVarRecomputeTangentsMethod = IConsoleManager::Get().FindConsoleVariable(TEXT("r.SkinCache.RecomputeTangents.Method"));
		if (!CVarRecomputeTangentsMethod || CVarRecomputeTangentsMethod->GetInt() != 1)
		{
			return false;
		}

		const int32 RecomputeTangentsMode = GetRecomputeTangentsMode();
		return RecomputeTangentsMode == 1 || (RecomputeTangentsMode == 2 && bAnySectionRecomputesTangents);
	}

	/** Render section to build, with its positions and indices in the layout copied to the render buffers. */
	struct FHalfEdgeSection
	{
		TConstArrayView<FVector3f> Positions;
		SkeletalMeshHalfEdgeBuilder::FSectionIndices Indices;

		/** Index value of Positions[0]. */
		uint32 SourceBaseVertex = 0;

		/** First vertex and index of the section in the LOD buffers. */
		uint32 BaseVertex = 0;
		uint32 BaseIndex = 0;
	};

	/** Sections of a LOD and the size of its buffers. */
	struct FHalfEdgeLOD
	{
		TArray<FHalfEdgeSection, TInlineAllocator<16>> Sections;
		uint32 NumVertices = 0;
		uint32 NumIndices = 0;
	};

	/** Positions of a range of vertices of the mesh, used in place. CopyMutableVertexBuffers copies them as they are to the position buffer. */
	TConstArrayView<FVector3f> GetHalfEdgePositions(const FMesh& Mesh, int32 FirstVertex, int32 VertexCount)
	{
		const FMeshBufferSet& VertexBuffers = Mesh.GetVertexBuffers();
		check(!VertexBuffers.IsDescriptor());
		check(VertexBuffers.GetElementSize(MUTABLE_VERTEXBUFFER_POSITION) == static_cast<int32>(sizeof(FVector3f)));

		const FVector3f* Positions = reinterpret_cast<const FVector3f*>(VertexBuffers.GetBufferData(MUTABLE_VERTEXBUFFER_POSITION));
		return TConstArrayView<FVector3f>(Positions + FirstVertex, VertexCount);
	}

	/** 16 or 32 bit indices of a range of the mesh, used in place. CopyMutableIndexBuffers copies them as they are to the index buffer. */
	SkeletalMeshHalfEdgeBuilder::FSectionIndices GetHalfEdgeIndices(const FMesh& Mesh, int32 FirstIndex, int32 IndexCount)
	{
		using SkeletalMeshHalfEdgeBuilder::FSectionIndices;

		const FMeshBufferSet& IndexBuffers = Mesh.GetIndexBuffers();
		check(!IndexBuffers.IsDescriptor());

		const uint8* IndexData = IndexBuffers.GetBufferData(0);
		if (IndexBuffers.GetElementSize(0) == static_cast<int32>(sizeof(uint16)))
		{
			return FSectionIndices(TInPlaceType<TConstArrayView<uint16>>(), reinterpret_cast<const uint16*>(IndexData) + FirstIndex, IndexCount);
		}

		return FSectionIndices(TInPlaceType<TConstArrayView<uint32>>(), reinterpret_cast<const uint32*>(IndexData) + FirstIndex, IndexCount);
	}

	/** A section of one of the LODs built together, with the data of its LOD. */
	struct FHalfEdgeSectionBuild
	{
		const FHalfEdgeSection* Section = nullptr;
		FHalfEdgeData* Data = nullptr;
		int32 LODIndex = 0;
		int32 NumIndices = 0;

		/** Only written by the worker that builds the section. */
		bool bSuccess = false;
	};

	void BuildHalfEdgeSection(FHalfEdgeSectionBuild& Build)
	{
		const FHalfEdgeSection& Section = *Build.Section;
		Build.bSuccess = SkeletalMeshHalfEdgeBuilder::BuildHalfEdges(Section.Positions, Section.Indices, Section.SourceBaseVertex, Section.BaseIndex,
			TArrayView<int32>(Build.Data->VertexToEdge.GetData() + Section.BaseVertex, Section.Positions.Num()),
			TArrayView<int32>(Build.Data->EdgeToTwinEdge.GetData() + Section.BaseIndex, Build.NumIndices));
	}

	/**
	 * Builds the sections of all the LODs in parallel, each LOD into arrays sized for it. Vertices and edges outside the
	 * sections have no half edges.
	 * @return The data of each LOD. Unset, with a warning, if a section of the LOD has an index outside its vertices.
	 *         Recompute tangents falls back to the scatter path, without seam welding. It is not an error of the generated mesh.
	 */
	TArray<TOptional<FHalfEdgeData>> BuildHalfEdgeLODs(TConstArrayView<FHalfEdgeLOD> LODs)
	{
		MUTABLE_CPUPROFILER_SCOPE(BuildHalfEdgeBuffers);

		TArray<TOptional<FHalfEdgeData>> Result;
		Result.SetNum(LODs.Num());

		TArray<FHalfEdgeSectionBuild> Builds;

		{
			MUTABLE_CPUPROFILER_SCOPE(BuildHalfEdgeBuffers_Allocate);

			for (int32 LODIndex = 0; LODIndex < LODs.Num(); ++LODIndex)
			{
				const FHalfEdgeLOD& LOD = LODs[LODIndex];

				// Each section overwrites its own ranges. The ranges of the render sections never overlap, so the sections can be
				// built in parallel.
				FHalfEdgeData& Data = Result[LODIndex].Emplace();
				Data.VertexToEdge.SetNumUninitialized(LOD.NumVertices);
				Data.EdgeToTwinEdge.SetNumUninitialized(LOD.NumIndices);
				FMemory::Memset(Data.VertexToEdge.GetData(), 0xFF, LOD.NumVertices * sizeof(int32));
				FMemory::Memset(Data.EdgeToTwinEdge.GetData(), 0xFF, LOD.NumIndices * sizeof(int32));
				static_assert(INDEX_NONE == -1);

				for (const FHalfEdgeSection& Section : LOD.Sections)
				{
					Builds.Add(FHalfEdgeSectionBuild
					{
						.Section    = &Section,
						.Data       = &Data,
						.LODIndex   = LODIndex,
						.NumIndices = SkeletalMeshHalfEdgeBuilder::GetNumIndices(Section.Indices)
					});
				}
			}
		}

		{
			MUTABLE_CPUPROFILER_SCOPE(BuildHalfEdgeBuffers_Sections);

			// Sections differ a lot in size. Workers take them largest first, whatever their LOD, so they end with similar amounts
			// of work. This thread builds the largest one while the others are built in parallel, so it rarely waits for a large
			// section of another worker, which makes the scheduler start oversubscription threads.
			Algo::SortBy(Builds, &FHalfEdgeSectionBuild::NumIndices, TGreater<>());

			if (!Builds.IsEmpty())
			{
				ParallelForWithPreWork(Builds.Num() - 1,
					[&Builds](int32 BuildIndex)
					{
						BuildHalfEdgeSection(Builds[BuildIndex + 1]);
					},
					[&Builds]()
					{
						BuildHalfEdgeSection(Builds[0]);
					},
					EParallelForFlags::Unbalanced);
			}
		}

		for (const FHalfEdgeSectionBuild& Build : Builds)
		{
			if (!Build.bSuccess && Result[Build.LODIndex].IsSet())
			{
				UE_LOGF(LogMutableCore, Warning, "Failed to build the half edge buffer of a generated skeletal mesh LOD. Recompute tangents will fall back to the scatter path, without seam welding.");
				Result[Build.LODIndex].Reset();
			}
		}

		return Result;
	}

	/** A section per surface with geometry that the skin cache recomputes tangents for, using the mesh buffers in place. */
	FHalfEdgeLOD GetHalfEdgeLOD(const FMesh& Mesh)
	{
		FHalfEdgeLOD LOD;
		LOD.NumVertices = static_cast<uint32>(Mesh.GetVertexCount());
		LOD.NumIndices = static_cast<uint32>(Mesh.GetIndexCount());

		const bool bOnlyRecomputeTangentSections = GetRecomputeTangentsMode() == 2;

		for (int32 SurfaceIndex = 0; SurfaceIndex < Mesh.GetSurfaceCount(); ++SurfaceIndex)
		{
			int32 FirstVertex;
			int32 VertexCount;
			int32 FirstIndex;
			int32 IndexCount;
			int32 FirstBone;
			int32 BoneCount;
			Mesh.GetSurface(SurfaceIndex, FirstVertex, VertexCount, FirstIndex, IndexCount, FirstBone, BoneCount);

			// Same ranges and condition as SetupRenderSections. Surfaces without geometry are disabled sections.
			if (!Mesh.Surfaces.IsValidIndex(SurfaceIndex) || VertexCount == 0 || IndexCount == 0)
			{
				continue;
			}

			if (bOnlyRecomputeTangentSections && !Mesh.Surfaces[SurfaceIndex].bRecomputeTangent)
			{
				continue;
			}

			// The indices of a mesh with several surfaces refer to the vertices of the whole mesh.
			LOD.Sections.Add(FHalfEdgeSection
			{
				.Positions        = GetHalfEdgePositions(Mesh, FirstVertex, VertexCount),
				.Indices          = GetHalfEdgeIndices(Mesh, FirstIndex, IndexCount),
				.SourceBaseVertex = static_cast<uint32>(FirstVertex),
				.BaseVertex       = static_cast<uint32>(FirstVertex),
				.BaseIndex        = static_cast<uint32>(FirstIndex) 
			});
		}

		return LOD;
	}

	/** A section per render section with a mesh that the skin cache recomputes tangents for, using each mesh's buffers in place. */
	FHalfEdgeLOD GetHalfEdgeLOD(
		const FSkeletalMeshLODRenderData& LODResource,
		TConstArrayView<TManagedPtr<const FMesh>> Meshes,
		TConstArrayView<int32> RenderToMutableMeshIndexMap)
	{
		FHalfEdgeLOD LOD;
		LOD.NumVertices = LODResource.StaticVertexBuffers.PositionVertexBuffer.GetNumVertices();
		LOD.NumIndices = static_cast<uint32>(LODResource.MultiSizeIndexContainer.GetIndexBuffer()->Num());

		const bool bOnlyRecomputeTangentSections = GetRecomputeTangentsMode() == 2;

		for (int32 SectionIndex = 0; SectionIndex < LODResource.RenderSections.Num(); ++SectionIndex)
		{
			const FSkelMeshRenderSection& RenderSection = LODResource.RenderSections[SectionIndex];
			const int32 MeshIndex = RenderToMutableMeshIndexMap[SectionIndex];

			// Same condition as InitSkeletalMeshLODRenderData. Sections without a mesh point to the collapsed triangle.
			const FMesh* Mesh = Meshes.IsValidIndex(MeshIndex) ? Meshes[MeshIndex].Get() : nullptr;
			if (!Mesh || !Mesh->GetVertexCount() || !Mesh->GetIndexCount())
			{
				continue;
			}

			if (bOnlyRecomputeTangentSections && !RenderSection.bRecomputeTangent)
			{
				continue;
			}

			// Each mesh has its own vertices, its indices are offset by the section base vertex when they are copied.
			// InitSkeletalMeshLODRenderData sets the section ranges from the same meshes.
			LOD.Sections.Add(FHalfEdgeSection
			{
				.Positions        = GetHalfEdgePositions(*Mesh, 0, Mesh->GetVertexCount()),
				.Indices          = GetHalfEdgeIndices(*Mesh, 0, Mesh->GetIndexCount()),
				.SourceBaseVertex = 0,
				.BaseVertex       = RenderSection.BaseVertexIndex,
				.BaseIndex        = RenderSection.BaseIndex 
			});
		}

		return LOD;
	}

	TArray<TOptional<FHalfEdgeData>> BuildHalfEdgeData(TConstArrayView<const FMesh*> Meshes)
	{
		TArray<FHalfEdgeLOD> LODs;
		LODs.Reserve(Meshes.Num());
		for (const FMesh* Mesh : Meshes)
		{
			LODs.Add(GetHalfEdgeLOD(*Mesh));
		}

		return BuildHalfEdgeLODs(LODs);
	}

	TOptional<FHalfEdgeData> BuildHalfEdgeData(
		const FSkeletalMeshLODRenderData& LODResource,
		TConstArrayView<TManagedPtr<const FMesh>> Meshes,
		TConstArrayView<int32> RenderToMutableMeshIndexMap)
	{
		const FHalfEdgeLOD LOD = GetHalfEdgeLOD(LODResource, Meshes, RenderToMutableMeshIndexMap);
		return MoveTemp(BuildHalfEdgeLODs(MakeArrayView(&LOD, 1))[0]);
	}

	void InitHalfEdgeBuffer(FSkeletalMeshLODRenderData& LODResource, FHalfEdgeData&& Data)
	{
		MUTABLE_CPUPROFILER_SCOPE(InitHalfEdgeBuffer);

		// The CPU data may still be there from a previous build. In editor it is not discarded when the RHI resource is created.
		LODResource.HalfEdgeBuffer.CleanUp();

		// Built from the same meshes as the LOD buffers.
		const int32 NumIndices = LODResource.MultiSizeIndexContainer.GetIndexBuffer()->Num();
		check(Data.VertexToEdge.Num() == static_cast<int32>(LODResource.StaticVertexBuffers.PositionVertexBuffer.GetNumVertices()));
		check(Data.EdgeToTwinEdge.Num() <= NumIndices);

		const int32 NumBuiltEdges = Data.EdgeToTwinEdge.Num();
		if (NumBuiltEdges < NumIndices)
		{
			Data.EdgeToTwinEdge.AddUninitialized(NumIndices - NumBuiltEdges);
			FMemory::Memset(Data.EdgeToTwinEdge.GetData() + NumBuiltEdges, 0xFF, (NumIndices - NumBuiltEdges) * sizeof(int32));
		}

		LODResource.HalfEdgeBuffer.Init(MoveTemp(Data.VertexToEdge), MoveTemp(Data.EdgeToTwinEdge));
	}
}
}
