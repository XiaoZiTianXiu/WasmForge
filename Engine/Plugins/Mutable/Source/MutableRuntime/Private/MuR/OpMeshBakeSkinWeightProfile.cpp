// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuR/OpMeshBakeSkinWeightProfile.h"

#include "MuR/Mesh.h"
#include "MuR/MeshPrivate.h"
#include "MuR/MutableTrace.h"

namespace UE::Mutable::Private
{

namespace
{
	/** Copy the influences of one profile entry to a vertex, converting the format if needed. */
	void ConvertSkinWeightProfileInfluences(
		uint8* DestBoneIndices, const bool bDest16BitBoneIndex,
		uint8* DestBoneWeights, const bool bDest16BitBoneWeight,
		const int32 DestNumInfluences,
		const uint8* SourceBoneIndices, const bool bSource16BitBoneIndex,
		const uint8* SourceBoneWeights, const bool bSource16BitBoneWeight,
		const int32 SourceNumInfluences)
	{
		// Influences are sorted by weight. If the vertex has room for less influences, the smaller ones are discarded.
		const int32 NumInfluences = FMath::Min(DestNumInfluences, SourceNumInfluences);

		const uint32 MaxDestWeight = bDest16BitBoneWeight ? MAX_uint16 : MAX_uint8;
		uint32 TotalDestWeight = 0;

		for (int32 InfluenceIndex = 0; InfluenceIndex < DestNumInfluences; ++InfluenceIndex)
		{
			uint16 BoneIndex = 0;
			uint32 BoneWeight = 0;

			if (InfluenceIndex < NumInfluences)
			{
				BoneIndex = bSource16BitBoneIndex
					? reinterpret_cast<const uint16*>(SourceBoneIndices)[InfluenceIndex]
					: SourceBoneIndices[InfluenceIndex];

				BoneWeight = bSource16BitBoneWeight
					? reinterpret_cast<const uint16*>(SourceBoneWeights)[InfluenceIndex]
					: SourceBoneWeights[InfluenceIndex];

				if (bSource16BitBoneWeight != bDest16BitBoneWeight)
				{
					BoneWeight = bDest16BitBoneWeight ? BoneWeight * 257 : BoneWeight >> 8;
				}
			}

			TotalDestWeight += BoneWeight;

			if (bDest16BitBoneIndex)
			{
				reinterpret_cast<uint16*>(DestBoneIndices)[InfluenceIndex] = BoneIndex;
			}
			else
			{
				check(BoneIndex <= MAX_uint8);
				DestBoneIndices[InfluenceIndex] = static_cast<uint8>(BoneIndex);
			}

			if (bDest16BitBoneWeight)
			{
				reinterpret_cast<uint16*>(DestBoneWeights)[InfluenceIndex] = static_cast<uint16>(BoneWeight);
			}
			else
			{
				DestBoneWeights[InfluenceIndex] = static_cast<uint8>(BoneWeight);
			}
		}

		// Discarding influences or precision denormalizes the weights. Add the difference to the first and most
		// prominent influence.
		if (TotalDestWeight > 0 && TotalDestWeight < MaxDestWeight)
		{
			const uint32 Deviation = MaxDestWeight - TotalDestWeight;

			if (bDest16BitBoneWeight)
			{
				reinterpret_cast<uint16*>(DestBoneWeights)[0] += static_cast<uint16>(Deviation);
			}
			else
			{
				DestBoneWeights[0] += static_cast<uint8>(Deviation);
			}
		}
	}
}


bool MeshBakeSkinWeightProfileInline(FMesh* Mesh, FName ProfileName)
{
	MUTABLE_CPUPROFILER_SCOPE(MeshBakeSkinWeightProfile);

	if (!Mesh || Mesh->IsReference())
	{
		return false;
	}

	const int32 ProfileIndex = Mesh->SkinWeightProfiles.IndexOfByPredicate(
		[ProfileName](const FSkinWeightProfile& Profile) { return Profile.Name == ProfileName; });

	if (ProfileIndex == INDEX_NONE)
	{
		return false;
	}

	const FSkinWeightProfile& Profile = Mesh->SkinWeightProfiles[ProfileIndex];

	// Descriptor meshes and profiles without data have nothing to bake, but the profile is discarded all the same
	// so the metadata matches the result of baking the profile into the mesh with data.
	const bool bHasData = !Mesh->VertexBuffers.IsDescriptor()
		&& Profile.NumBoneInfluences > 0
		&& !Profile.VertexIndexToInfluenceOffset.IsEmpty();

	if (bHasData)
	{
		const UntypedMeshBufferIterator BoneIndicesIterBegin(Mesh->VertexBuffers, EMeshBufferSemantic::BoneIndices, 0);
		const UntypedMeshBufferIterator BoneWeightsIterBegin(Mesh->VertexBuffers, EMeshBufferSemantic::BoneWeights, 0);

		// A mesh without skinning has nothing to override.
		if (BoneIndicesIterBegin.ptr() && BoneWeightsIterBegin.ptr())
		{
			const EMeshBufferFormat BoneIndexFormat = BoneIndicesIterBegin.GetFormat();
			const EMeshBufferFormat BoneWeightFormat = BoneWeightsIterBegin.GetFormat();

			const bool bSupportedFormats =
				(BoneIndexFormat == EMeshBufferFormat::UInt8 || BoneIndexFormat == EMeshBufferFormat::UInt16) &&
				(BoneWeightFormat == EMeshBufferFormat::NUInt8 || BoneWeightFormat == EMeshBufferFormat::NUInt16) &&
				BoneIndicesIterBegin.GetComponents() == BoneWeightsIterBegin.GetComponents();

			if (ensure(bSupportedFormats))
			{
				const bool bDest16BitBoneIndex = BoneIndexFormat == EMeshBufferFormat::UInt16;
				const bool bDest16BitBoneWeight = BoneWeightFormat == EMeshBufferFormat::NUInt16;
				const int32 DestNumInfluences = BoneIndicesIterBegin.GetComponents();

				const int32 DestBoneIndicesSize = DestNumInfluences * (bDest16BitBoneIndex ? 2 : 1);
				const int32 DestBoneWeightsSize = DestNumInfluences * (bDest16BitBoneWeight ? 2 : 1);

				const int32 SourceNumInfluences = Profile.NumBoneInfluences;
				const int32 SourceBoneIndicesStride = SourceNumInfluences * (Profile.bUse16BitBoneIndex ? 2 : 1);
				const int32 SourceBoneWeightsStride = SourceNumInfluences * (Profile.bUse16BitBoneWeight ? 2 : 1);

				check(Profile.BoneWeights.Num() / SourceBoneWeightsStride == Profile.BoneIDs.Num() / SourceBoneIndicesStride);

				// Only used to validate the profile data.
				[[maybe_unused]] const uint32 NumVertices = static_cast<uint32>(Mesh->GetVertexCount());
				[[maybe_unused]] const uint32 NumSourceWeights = static_cast<uint32>(Profile.BoneIDs.Num() / SourceBoneIndicesStride);

				// Raw access to the buffers. The format is the same for all the vertices, resolve it only once.
				uint8* const DestBoneIndicesBegin = BoneIndicesIterBegin.ptr();
				uint8* const DestBoneWeightsBegin = BoneWeightsIterBegin.ptr();
				const SIZE_T DestBoneIndicesElementSize = static_cast<SIZE_T>(BoneIndicesIterBegin.GetElementSize());
				const SIZE_T DestBoneWeightsElementSize = static_cast<SIZE_T>(BoneWeightsIterBegin.GetElementSize());

				const uint8* const SourceBoneIndicesBegin = Profile.BoneIDs.GetData();
				const uint8* const SourceBoneWeightsBegin = Profile.BoneWeights.GetData();

				const bool bSameFormat =
					Profile.bUse16BitBoneIndex == bDest16BitBoneIndex &&
					Profile.bUse16BitBoneWeight == bDest16BitBoneWeight;

				if (bSameFormat && SourceNumInfluences == DestNumInfluences)
				{
					// The usual case. The influences can be copied as they are.
					for (const FSkinWeightProfile::FVertexInfo& VertexInfo : Profile.VertexIndexToInfluenceOffset)
					{
						check(VertexInfo.VertexIndex < NumVertices);
						check(VertexInfo.InfluenceOffset < NumSourceWeights);

						FMemory::Memcpy(DestBoneIndicesBegin + VertexInfo.VertexIndex * DestBoneIndicesElementSize,
							SourceBoneIndicesBegin + VertexInfo.InfluenceOffset * SourceBoneIndicesStride, SourceBoneIndicesStride);

						FMemory::Memcpy(DestBoneWeightsBegin + VertexInfo.VertexIndex * DestBoneWeightsElementSize,
							SourceBoneWeightsBegin + VertexInfo.InfluenceOffset * SourceBoneWeightsStride, SourceBoneWeightsStride);
					}
				}
				else if (bSameFormat && SourceNumInfluences < DestNumInfluences)
				{
					// The profile has less influences than the vertices. Pad with zeros the unused ones.
					const int32 BoneIndicesPaddingSize = DestBoneIndicesSize - SourceBoneIndicesStride;
					const int32 BoneWeightsPaddingSize = DestBoneWeightsSize - SourceBoneWeightsStride;

					for (const FSkinWeightProfile::FVertexInfo& VertexInfo : Profile.VertexIndexToInfluenceOffset)
					{
						check(VertexInfo.VertexIndex < NumVertices);
						check(VertexInfo.InfluenceOffset < NumSourceWeights);

						uint8* DestBoneIndices = DestBoneIndicesBegin + VertexInfo.VertexIndex * DestBoneIndicesElementSize;
						FMemory::Memcpy(DestBoneIndices, SourceBoneIndicesBegin + VertexInfo.InfluenceOffset * SourceBoneIndicesStride, SourceBoneIndicesStride);
						FMemory::Memzero(DestBoneIndices + SourceBoneIndicesStride, BoneIndicesPaddingSize);

						uint8* DestBoneWeights = DestBoneWeightsBegin + VertexInfo.VertexIndex * DestBoneWeightsElementSize;
						FMemory::Memcpy(DestBoneWeights, SourceBoneWeightsBegin + VertexInfo.InfluenceOffset * SourceBoneWeightsStride, SourceBoneWeightsStride);
						FMemory::Memzero(DestBoneWeights + SourceBoneWeightsStride, BoneWeightsPaddingSize);
					}
				}
				else
				{
					// Slow path. The format has to be converted.
					for (const FSkinWeightProfile::FVertexInfo& VertexInfo : Profile.VertexIndexToInfluenceOffset)
					{
						check(VertexInfo.VertexIndex < NumVertices);
						check(VertexInfo.InfluenceOffset < NumSourceWeights);

						ConvertSkinWeightProfileInfluences(
							DestBoneIndicesBegin + VertexInfo.VertexIndex * DestBoneIndicesElementSize, bDest16BitBoneIndex,
							DestBoneWeightsBegin + VertexInfo.VertexIndex * DestBoneWeightsElementSize, bDest16BitBoneWeight,
							DestNumInfluences,
							SourceBoneIndicesBegin + VertexInfo.InfluenceOffset * SourceBoneIndicesStride, Profile.bUse16BitBoneIndex,
							SourceBoneWeightsBegin + VertexInfo.InfluenceOffset * SourceBoneWeightsStride, Profile.bUse16BitBoneWeight,
							SourceNumInfluences);
					}
				}
			}
		}
	}

	// Discard the baked profile.
	Mesh->SkinWeightProfiles.RemoveAt(ProfileIndex);

	return true;
}

}
