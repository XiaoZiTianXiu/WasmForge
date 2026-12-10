// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace ASDCore
{

//--------------------------------------------------------------------------------------------------
// ASD file compression
//--------------------------------------------------------------------------------------------------

// Explicit byte shifts (not multi-char literals) so the on-disk value is stable across
// compilers -- multi-char literals are implementation-defined in C++.
inline constexpr uint32 PSDBCompressedMagic = (uint32('C') << 24) | (uint32('P') << 16) | (uint32('D') << 8) | uint32('B');
inline constexpr uint32 SODBCompressedMagic = (uint32('C') << 24) | (uint32('S') << 16) | (uint32('D') << 8) | uint32('B');

// MinChunkSize (in MB) bounds for CompressFileInPlace's MinChunkSize argument. Default 32 MB
// matches historical production: >50 MB/s encode, ratio ~13 % worse than 128 MB chunks but
// ~3-4x faster. Bigger = better ratio + less parallelism.
inline constexpr int32 DefaultCompressChunkSizeMB = 32;
inline constexpr int32 MinCompressChunkSizeMB     = 1;
inline constexpr int32 MaxCompressChunkSizeMB     = 1024;

/** Compress FilePath in place via sibling temp + atomic rename. Original preserved on failure.
 *  MinChunkSize forwards to FOodleDataCompression::CompressParallel; bigger = better ratio +
 *  less parallelism.
 *  Thread/process safety: callers must serialize access per-FilePath. No internal locking;
 *  concurrent compressors of the same file will race the temp+rename. Current dispatch
 *  models (coordinator pre-decompress loop, per-worker output paths) make this a non-issue. */
ASDCORE_API bool CompressFileInPlace(const FString& FilePath, uint32 Magic, int64 MinChunkSize);

/** Decompress FilePath in place via sibling temp + atomic rename. No-op (returns true) if the
 *  file is already uncompressed -- safe to call unconditionally. Original preserved on failure.
 *  Thread/process safety: same caveat as CompressFileInPlace -- callers must serialize per-FilePath. */
ASDCORE_API bool DecompressFileInPlace(const FString& FilePath, uint32 ExpectedMagic);

} // namespace ASDCore
