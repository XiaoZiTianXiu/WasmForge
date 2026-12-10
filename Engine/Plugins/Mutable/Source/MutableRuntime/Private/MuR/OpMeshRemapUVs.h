// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "MuR/Operations.h"

namespace UE::Mutable::Private
{
	class FMesh;
	struct FMutableMeshUVChannelInfo;
}


namespace UE::Mutable::Private
{
	enum class EMeshRemapUVsResult : uint8
	{
		/** The texture coordinates have been remapped. */
		Remapped,

		/** The texture coordinates have been remapped, but some of the source channels were missing. Their targets have been set to zero. */
		MissingSources,

		/** The texture coordinates cannot be remapped: they are split in several buffers, share their buffer with other data,
		 * have a channel with less than two components, or have an invalid or repeated channel index. The mesh has not been modified. */
		Unsupported
	};

	/** Remap the texture coordinates channels of the mesh. Target channel i is copied from source channel UVSources[i],
	 * or set to zero if UVSources[i] is MUTABLE_REMAP_UVS_NONE or the mesh does not have that channel.
	 * The resulting mesh has as many channels as needed to hold the last one that receives texture coordinates, with a minimum
	 * of one zeroed channel so that the texture coordinates buffer is kept. A mesh without texture coordinates is not modified. */
	EMeshRemapUVsResult MeshRemapUVs(FMesh& Mesh, const int8 (&UVSources)[MUTABLE_MAX_UV_CHANNELS]);

	/** Remap the texture streaming densities of a material slot the same way MeshRemapUVs remaps its texture coordinates,
	 * so that every channel keeps the density of the coordinates it now holds. Channels that do not receive texture
	 * coordinates get a zero density, except channel 0, which keeps its density since the texture streamer falls back to it. */
	void RemapUVChannelDensities(FMutableMeshUVChannelInfo& Densities, const int8 (&UVSources)[MUTABLE_MAX_UV_CHANNELS]);
}
