// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/StringFwd.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "IO/IoChunkId.h"
#include "IO/IoStatus.h"
#include "Serialization/AsyncLoading2.h"
#include "Serialization/CompactBinary.h"

namespace UE { class FZenStoreHttpClient; }

namespace UE::IoStore::Private
{

struct FBulkDataSegment
{
	FIoChunkId	ChunkId{};
	uint64		Offset = 0;
	uint64		Size = 0;
	// UFS path of the chunk this segment references, carried on the wire so the reader does
	// not have to resolve ChunkId back to the oplog.
	FString		UfsPath;
};

struct FContainerChunkFile
{
	FIoChunkId					ChunkId{};
	FString						PackageName;
	FString						FilePath;
	FString						UfsPath;
	uint64						Size = 0;
	bool						bCompress = true;
	bool						bEncrypt = false;
	bool						bRehydrate = false;
	TArray<FBulkDataMapEntry>	BulkDataMap;
	TArray<FBulkDataSegment>	BulkDataSegments;
};

struct FContainerChunk
{
	uint32	ContainerChunkId = MAX_uint32;
	FString Name;
	FString EncryptionKeyGuid;
	FString Path;
	bool	bOnDemand = false;
	bool	bSigned = false;
	bool	bEncryptIndex = false;
	TArray<FContainerChunkFile> Files;
};

struct FChunkAssignment
{
	TArray<FContainerChunk> Containers;

	/**
	 * Read a ChunkAssignment payload from a Zen oplog. Each file entry is self-describing
	 * (id / pkg / ufs / path)
	 *
	 * Fetches the oplog itself, then delegates the attachment read + CB parse to ParseFromOplog.
	 * Used by standalone tools (e.g. ChunkAssignerCommandlet) that only have a ProjectId /
	 * OplogId in scope and no FCookedPackageStore.
	 *
	 * This is the centralized reader of a chunk assignment op
	 * produced by AutomationScripts.Oplog.ChunkAssignmentJsonWriter::WriteOp.
	 */
	static IOSTOREUTILITIES_API TIoStatusOr<FChunkAssignment> FromOplog(const FString& ProjectId, const FString& OplogId);

	/**
	 * Parse a ChunkAssignment op out of an already-fetched oplog. Used by FCookedPackageStore,
	 * which has already done GetOplog().Get() and built ZenStoreClient as part of
	 * LoadProjectStore / LoadManifest — no second HTTP fetch happens here.
	 *
	 * Finds the "ChunkAssignment" key, ReadChunks the attachment via ZenClient, and delegates
	 * to FromCbObject. Returns EIoErrorCode::NotFound when the op is absent (an expected case
	 * for oplogs that don't carry a chunk assignment).
	 */
	static IOSTOREUTILITIES_API TIoStatusOr<FChunkAssignment> ParseFromOplog(const FCbObject& OplogObject, UE::FZenStoreHttpClient& ZenClient);

	/**
	 * Pure compact-binary parser. Both FromOplog and ParseFromOplog funnel through here.
	 * Each file entry carries its own id / pkg / ufs / path,
	 */
	static IOSTOREUTILITIES_API bool FromCbObject(const FCbObject& AssignmentOp, FChunkAssignment& OutAssignment);
};

} // namespace UE::IoStore::Private
