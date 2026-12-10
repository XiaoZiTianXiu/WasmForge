// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Data/ChunkData.h"
#include "Generation/CloudEnumeration.h"

class FBuildPatchAppManifest;

inline uint32 GetTypeHash(const FSetElementId A)
{
	return A.AsInteger();
}

namespace BuildPatchServices
{
	class FBlockStructure;
	class FBloomFilter;
	class IManifestBuildStreamer;

	typedef FGuid FDeltaChunkId;
	typedef FSetElementId FFilenameId;

	struct FChunkBuildReferenceSourceFile
	{
		FFilenameId Filename;
		TSet<FString> Tagset;
		uint64 Location;
	};

	struct FChunkBuildReference
	{
		TArray<FChunkPart> ChunkParts;
		TArray<FChunkBuildReferenceSourceFile> FileReferences;
	};

	class IDeltaChunkEnumeration
	{
	public:
		virtual ~IDeltaChunkEnumeration() = default;
		virtual void Run() = 0;
		virtual bool IsComplete() const = 0;
		virtual bool IsSuccess() const = 0;
		virtual const TSet<uint64>& GetChunkInventory() const = 0;
		virtual const FBloomFilter& GetChunkInventoryBloomFilter() const = 0;
		virtual const TMap<FDeltaChunkId, FChunkBuildReference>& GetChunkBuildReferences() const = 0;
		virtual FFilenameId MakeFilenameId(const FString& Filename) = 0;
		virtual FFilenameId GetFilenameId(const FString& Filename) const = 0;
		virtual const FString& GetFilename(const FFilenameId& Filename) const = 0;
		virtual const TSet<FDeltaChunkId>* GetIdenticalChunks(const FSHAHash& SHAHash) const = 0;
	};

	class FDeltaChunkEnumerationFactory
	{
	public:
		static IDeltaChunkEnumeration* Create(IManifestBuildStreamer* Streamer, FStatsCollector* StatsCollector, const FBuildPatchAppManifest& Manifest, const uint32 WindowSize, const TMap<FString, FString>& InAliasedTags, const TSet<FString>& InIgnoredTags);
	};
}
