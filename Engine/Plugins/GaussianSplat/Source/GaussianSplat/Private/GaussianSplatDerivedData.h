// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

#if WITH_EDITORONLY_DATA

#include "GaussianSplatFormats.h"
#include "IO/IoHash.h"

namespace UE::DerivedData { class ICache; }

namespace GaussianSplat::DerivedData
{

inline constexpr uint64 DefaultChunkSizeInBytes = 64ull * 1024 * 1024;

struct FChunk
{
	FGaussianSplatFormat::FDataRange Range;
	FIoHash Hash;
};

struct FManifest
{
	uint64 NumSplats = 0;
	uint64 NumClusters = 0;
	uint64 ChunkSizeInBytes = 0;
	FGaussianSplatFormatQuantized Metadata;
	TArray<FGaussianSplatFormat::FDataRange> Levels;
	TArray<FChunk> Chunks;
};

bool BuildManifest(const FGaussianSplatFormatQuantized& Format, uint64 ChunkSizeInBytes, FManifest& OutManifest);

bool ReadCache(
	UE::DerivedData::ICache& Cache,
	const FString& DerivedDataKey,
	const FString& Name,
	uint64 ChunkSizeInBytes,
	FGaussianSplatFormatQuantized& OutFormat
);

bool WriteCache(
	UE::DerivedData::ICache& Cache,
	const FString& DerivedDataKey,
	const FString& Name,
	const FGaussianSplatFormatQuantized& Format,
	uint64 ChunkSizeInBytes
);

}

#endif
