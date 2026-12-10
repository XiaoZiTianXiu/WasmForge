// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	DistanceFieldMipPack.h

	Mesh distance field mips cooked in a packed form.

	With r.DistanceFields.PackedMips on, the cook writes each mip of a mesh distance field (the always-loaded mip in the
	package, the streamed mips in the bulk data) as a lossless transform the container's compressor codes several times
	smaller (DistanceFieldMipPackCodec.h). The runtime recognises a packed mip from its bytes: the always-loaded mip is
	restored when the package loads (FDistanceFieldVolumeData::Serialize), a streamed mip on a task its read's completion
	starts, before its bricks are uploaded (DistanceFieldStreaming.cpp). Raw mips (the default cook) pass through unchanged.
=============================================================================*/

#pragma once

#include "CoreTypes.h"

class FSparseDistanceFieldMip;

namespace UE::DistanceFieldMipPack
{
	/** The size of the mip's raw bytes: its indirection table, then its bricks. */
	ENGINE_API int64 RawSize(const FSparseDistanceFieldMip& Mip);

	/** True when Data (Size bytes) is this mip in the packed form. */
	ENGINE_API bool IsPacked(const FSparseDistanceFieldMip& Mip, const uint8* Data, int64 Size);

	/**
	 * Restores the raw mip into Out (OutSize == RawSize(Mip)) from its packed form. False when Data is not a well-formed
	 * packed form of this mip; Out is then filled with an empty mip (no bricks referenced).
	 */
	ENGINE_API bool Unpack(const FSparseDistanceFieldMip& Mip, const uint8* Data, int64 Size, uint8* Out, int64 OutSize);

	/**
	 * True when the volume data (FDistanceFieldVolumeData::GetId()) was loaded with a packed always-loaded mip: a hint
	 * that its streamed mips are packed too (the streaming then starts their unpacking as their reads complete). A packed
	 * streamed mip without the hint is still recognised and restored, at its upload.
	 */
	ENGINE_API bool HasPackedMips(uint64 VolumeDataId);
}
