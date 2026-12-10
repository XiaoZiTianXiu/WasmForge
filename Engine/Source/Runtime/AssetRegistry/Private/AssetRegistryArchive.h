// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetRegistry/AssetDataTagMapSerializationDetails.h"
#include "AssetRegistry/AssetRegistrySerializationDetails.h"
#include "AssetRegistry/AssetRegistryStateSerialization.h"
#include "ChunkedCompressedMemoryArchive.h"
#include "UObject/NameBatchSerialization.h"

struct FAssetData;
struct FAssetRegistrySerializationOptions;

// Header containing versioning & data stripping information for a serialized asset registry state.
struct FAssetRegistryHeader
{
	FAssetRegistryVersion::Type Version = FAssetRegistryVersion::LatestVersion;
	bool bFilterEditorOnlyData = false; // True if editor only data has been removed/should be removed while saving 

	void SerializeHeader(FArchive& Ar);
};

/** @see FAssetRegistryWriter */
class FAssetRegistryReader : public FArchiveProxy
{
public:
	/// @param InBackingFile shared pointer to a class that allows mapping the underlying file into memory
	/// @param NumWorkers > 0 for parallel loading
	FAssetRegistryReader(FArchive& Inner, TSharedPtr<UE::AssetRegistry::FMemoryMappedFile> InBackingFile,
		const FixedTagPrivate::FWeakStorePtr& PreviousLoadedStore, int32 NumWorkers, FAssetRegistryHeader Header);
	~FAssetRegistryReader();
	const TRefCountPtr<const FixedTagPrivate::FStore>& GetTags() const;

	virtual FArchive& operator<<(FName& Value) override;

	void SerializeTagsAndBundles(FAssetData& Out);
	void SerializeTagsAndBundlesOldVersion(FAssetData& Out, FAssetRegistryVersion::Type Version);

	void WaitForTasks();

private:
	TArray<FDisplayNameEntryId> Names;
	TRefCountPtr<const FixedTagPrivate::FStore> Tags;
	TFuture<void> Task;

	friend FAssetDataTagMapSharedView LoadTags(FAssetRegistryReader& Reader);
};

#if ALLOW_NAME_BATCH_SAVING

/**
 * Holds StateBodyArchive. Must be FAssetRegistryWriter's first base so the archive is
 * fully constructed before FArchiveProxy's base ctor copies state from its InnerArchive.
 */
class FAssetRegistryWriterBase
{
protected:
	explicit FAssetRegistryWriterBase(int64 ChunkSizeBytes) : StateBodyArchive(ChunkSizeBytes) {}
	FChunkedCompressedMemoryArchive StateBodyArchive;
};

struct FAssetRegistryWriterOptions
{
	FAssetRegistryWriterOptions() = default;
	explicit FAssetRegistryWriterOptions(const FAssetRegistrySerializationOptions& Options);

	FixedTagPrivate::FOptions Tags;

	/** Logical chunk size used for the writer's compressed scratch buffer. */
	int64 ChunkSizeBytes = 256 * 1024;

	/** Override the chunked scratch buffer's logical chunk size for this writer. */
	void SetChunkSizeBytes(int64 InBytes) { ChunkSizeBytes = InBytes; }
};

/**
 * Indexes FName and tag maps and serializes out deduplicated indices instead.
 *
 * Unlike previous FNameTableArchiveWriter:
 * - Name data stored as name batches, which is faster
 * - Name batch is written as a header instead of footer for faster seek-free loading
 * - Numberless FNames are serialized as a single 32-bit int
 * - Deduplicates all tag values, not just names
 *
 * Use in conjunction with FNameBatchReader.
 *
 * Data is written to inner archive in destructor to achieve seek-free loading.
 */
class FAssetRegistryWriter : public FAssetRegistryWriterBase, public FArchiveProxy
{
public:
	FAssetRegistryWriter(const FAssetRegistryWriterOptions& Options, FArchive& Out);
	~FAssetRegistryWriter();

	virtual FArchive& operator<<(FName& Value) override;

	void SerializeTagsAndBundles(const FAssetData& In);

private:
	TMap<FDisplayNameEntryId, uint32> Names;
	FixedTagPrivate::FStoreBuilder Tags;
	FArchive& TargetAr;

	friend void SaveTags(FAssetRegistryWriter& Writer, const FAssetDataTagMapSharedView& Map);
};

#endif
