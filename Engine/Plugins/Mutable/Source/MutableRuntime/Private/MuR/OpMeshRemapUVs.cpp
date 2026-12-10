// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "OpMeshRemapUVs.h"

#include "MeshUVChannelInfo.h"
#include "MuR/ConvertData.h"
#include "MuR/Mesh.h"
#include "MuR/MeshBufferUtils.h"
#include "MuR/MutableMeshUVChannelInfo.h"
#include "MuR/MutableTrace.h"
#include "MuR/Operations.h"


static_assert(MAX_TEXCOORDS == MUTABLE_MAX_UV_CHANNELS, "Mutable UV remapping assumes the engine texture coordinates limit.");
static_assert(TEXSTREAM_MAX_NUM_UVCHANNELS == MUTABLE_MAX_UV_CHANNELS, "Mutable UV densities remapping assumes the texture streaming UV channels limit.");


UE::Mutable::Private::EMeshRemapUVsResult UE::Mutable::Private::MeshRemapUVs(FMesh& Mesh, const int8 (&UVSources)[MUTABLE_MAX_UV_CHANNELS])
{
	MUTABLE_CPUPROFILER_SCOPE(MeshRemapUVs);

	FMeshBufferSet& VertexBuffers = Mesh.GetVertexBuffers();

	// Find the buffer with the texture coordinates channels.
	int32 TexCoordsBufferIndex = INDEX_NONE;
	for (int32 BufferIndex = 0; BufferIndex < VertexBuffers.Buffers.Num(); ++BufferIndex)
	{
		if (VertexBuffers.Buffers[BufferIndex].HasSemantic(EMeshBufferSemantic::TexCoords))
		{
			if (TexCoordsBufferIndex != INDEX_NONE)
			{
				// Texture coordinates split in several buffers are not supported.
				return EMeshRemapUVsResult::Unsupported;
			}

			TexCoordsBufferIndex = BufferIndex;
		}
	}

	if (TexCoordsBufferIndex == INDEX_NONE)
	{
		// No texture coordinates to remap. Any source channel requested is missing.
		for (int32 TargetIndex = 0; TargetIndex < MUTABLE_MAX_UV_CHANNELS; ++TargetIndex)
		{
			if (UVSources[TargetIndex] != MUTABLE_REMAP_UVS_NONE)
			{
				return EMeshRemapUVsResult::MissingSources;
			}
		}

		return EMeshRemapUVsResult::Remapped;
	}

	FMeshBuffer& Buffer = VertexBuffers.Buffers[TexCoordsBufferIndex];

	// The conversion to USkeletalMesh copies the texture coordinates buffer by position, so it can only contain texture coordinates.
	int32 ChannelOfSourceIndex[MUTABLE_MAX_UV_CHANNELS];
	for (int32& ChannelIndex : ChannelOfSourceIndex)
	{
		ChannelIndex = INDEX_NONE;
	}

	const int32 NumSourceChannels = Buffer.Channels.Num();
	for (int32 ChannelIndex = 0; ChannelIndex < NumSourceChannels; ++ChannelIndex)
	{
		const FMeshBufferChannel& Channel = Buffer.Channels[ChannelIndex];
		if (Channel.Semantic != EMeshBufferSemantic::TexCoords || Channel.ComponentCount < 2 ||
			Channel.SemanticIndex < 0 || Channel.SemanticIndex >= MUTABLE_MAX_UV_CHANNELS)
		{
			return EMeshRemapUVsResult::Unsupported;
		}

		if (ChannelOfSourceIndex[Channel.SemanticIndex] != INDEX_NONE)
		{
			// Several channels with the same texture coordinates index are ambiguous.
			return EMeshRemapUVsResult::Unsupported;
		}

		ChannelOfSourceIndex[Channel.SemanticIndex] = ChannelIndex;
	}

	// Resolve the source channel of every target channel.
	int32 SourceChannelOfTarget[MUTABLE_MAX_UV_CHANNELS];
	int32 NumTargetChannels = 0;
	bool bMissingSources = false;
	bool bHighPrecision = false;
	for (int32 TargetIndex = 0; TargetIndex < MUTABLE_MAX_UV_CHANNELS; ++TargetIndex)
	{
		const int32 SourceIndex = UVSources[TargetIndex];

		int32 SourceChannelIndex = INDEX_NONE;
		if (SourceIndex >= 0 && SourceIndex < MUTABLE_MAX_UV_CHANNELS)
		{
			SourceChannelIndex = ChannelOfSourceIndex[SourceIndex];
		}

		if (SourceIndex != MUTABLE_REMAP_UVS_NONE && SourceChannelIndex == INDEX_NONE)
		{
			bMissingSources = true;
		}

		SourceChannelOfTarget[TargetIndex] = SourceChannelIndex;
		if (SourceChannelIndex != INDEX_NONE)
		{
			NumTargetChannels = TargetIndex + 1;
			bHighPrecision = bHighPrecision || Buffer.Channels[SourceChannelIndex].Format == EMeshBufferFormat::Float32;
		}
	}

	const EMeshRemapUVsResult Result = bMissingSources ? EMeshRemapUVsResult::MissingSources : EMeshRemapUVsResult::Remapped;

	// Nothing to do if every channel stays where it is.
	bool bIsIdentity = NumTargetChannels == NumSourceChannels;
	for (int32 TargetIndex = 0; bIsIdentity && TargetIndex < NumTargetChannels; ++TargetIndex)
	{
		bIsIdentity = SourceChannelOfTarget[TargetIndex] == TargetIndex && Buffer.Channels[TargetIndex].SemanticIndex == TargetIndex;
	}

	if (bIsIdentity)
	{
		return Result;
	}

	// Keep one zeroed channel if no target channel receives texture coordinates, so that the mesh keeps its texture coordinates buffer.
	NumTargetChannels = FMath::Max(NumTargetChannels, 1);

	const uint32 SourceElementSize = Buffer.ElementSize;
	const TArray<FMeshBufferChannel> SourceChannels = Buffer.Channels;
	const FMeshBuffer::TMemoryTrackedArray<uint8> SourceData = MoveTemp(Buffer.Data);
	Buffer.Data.Reset();

	// Rebuilt in the same buffer to keep the buffer order.
	MeshBufferUtils::SetupTexCoordinatesBuffer(TexCoordsBufferIndex, NumTargetChannels, bHighPrecision, VertexBuffers);

	if (VertexBuffers.IsDescriptor())
	{
		return Result;
	}

	FMemory::Memzero(Buffer.Data.GetData(), Buffer.Data.Num());

	const uint32 TargetElementSize = Buffer.ElementSize;
	const int32 NumVertices = VertexBuffers.GetElementCount();
	check(SourceData.Num() >= int64(NumVertices) * SourceElementSize);

	for (int32 TargetIndex = 0; TargetIndex < NumTargetChannels; ++TargetIndex)
	{
		const int32 SourceChannelIndex = SourceChannelOfTarget[TargetIndex];
		if (SourceChannelIndex == INDEX_NONE)
		{
			continue;
		}

		const FMeshBufferChannel& SourceChannel = SourceChannels[SourceChannelIndex];
		const FMeshBufferChannel& TargetChannel = Buffer.Channels[TargetIndex];

		if (SourceChannel.Format == TargetChannel.Format)
		{
			// Same format, so only the first two components have to be copied.
			const SIZE_T CopySize = 2 * GetMeshFormatData(SourceChannel.Format).SizeInBytes;
			for (int32 VertexIndex = 0; VertexIndex < NumVertices; ++VertexIndex)
			{
				const uint8* Source = SourceData.GetData() + VertexIndex * SourceElementSize + SourceChannel.Offset;
				uint8* Target = Buffer.Data.GetData() + VertexIndex * TargetElementSize + TargetChannel.Offset;
				FMemory::Memcpy(Target, Source, CopySize);
			}
		}
		else
		{
			for (int32 VertexIndex = 0; VertexIndex < NumVertices; ++VertexIndex)
			{
				const uint8* Source = SourceData.GetData() + VertexIndex * SourceElementSize + SourceChannel.Offset;
				uint8* Target = Buffer.Data.GetData() + VertexIndex * TargetElementSize + TargetChannel.Offset;

				for (int32 Component = 0; Component < 2; ++Component)
				{
					ConvertData(Component, Target, TargetChannel.Format, Source, SourceChannel.Format);
				}
			}
		}
	}

	return Result;
}

void UE::Mutable::Private::RemapUVChannelDensities(FMutableMeshUVChannelInfo& Densities, const int8 (&UVSources)[MUTABLE_MAX_UV_CHANNELS])
{
	const FMutableMeshUVChannelInfo SourceDensities = Densities;
	for (int32 TargetIndex = 0; TargetIndex < MUTABLE_MAX_UV_CHANNELS; ++TargetIndex)
	{
		const int32 SourceIndex = UVSources[TargetIndex];
		Densities.Densities[TargetIndex] = SourceIndex >= 0 && SourceIndex < MUTABLE_MAX_UV_CHANNELS
			? SourceDensities.Densities[SourceIndex]
			: 0.f;
	}

	// The texture streamer falls back to channel 0, and a zero density there keeps every texture of the slot at its lowest MIP.
	if (Densities.Densities[0] <= 0.f)
	{
		Densities.Densities[0] = SourceDensities.Densities[0];
	}
}
