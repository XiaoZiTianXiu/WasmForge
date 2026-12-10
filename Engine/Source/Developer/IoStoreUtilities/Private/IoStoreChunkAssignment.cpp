// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "IoStoreChunkAssignment.h"

#include "Containers/Map.h"
#include "IO/IoBuffer.h"
#include "IO/IoHash.h"
#include "Logging/LogMacros.h"
#include "Memory/SharedBuffer.h"
#include "Serialization/CompactBinary.h"
#include "ZenStoreHttpClient.h"

DEFINE_LOG_CATEGORY_STATIC(LogIoStoreChunkAssignment, Log, All);

namespace UE::IoStore::Private
{

namespace
{

static bool TryFindChunkAssignmentAttachmentHash(const FCbObject& OplogObject, FIoHash& OutHash)
{
	for (FCbFieldView EntryField : OplogObject["entries"].AsArrayView())
	{
		FCbObjectView EntryObj = EntryField.AsObjectView();
		if (EntryObj["key"].AsString() != UTF8TEXTVIEW("ChunkAssignment"))
		{
			continue;
		}
		FCbFieldView ValueField = EntryObj["value"];
		if (ValueField.IsBinaryAttachment() || ValueField.IsHash())
		{
			OutHash = ValueField.AsHash();
			return true;
		}
	}
	return false;
}

// Set a 12-byte FIoChunkId directly from a compact-binary "id" field (an FCbObjectId).
static void SetChunkIdFromField(FCbFieldView Field, FIoChunkId& OutChunkId)
{
	if (!Field.HasValue())
	{
		return;
	}
	OutChunkId.Set(Field.AsObjectId().GetView());
}

static void ParseBulkDataMap(FCbFieldView Field, TArray<FBulkDataMapEntry>& Out)
{
	if (!Field.HasValue())
	{
		return;
	}
	FCbArrayView Array = Field.AsArrayView();
	Out.Reserve(Array.Num());
	for (FCbFieldView EntryField : Array)
	{
		FCbObjectView		EntryObj	= EntryField.AsObjectView();
		FBulkDataMapEntry&	Entry		= Out.AddDefaulted_GetRef();
		Entry.SerialOffset			= EntryObj["offset"].AsInt64();
		Entry.DuplicateSerialOffset	= EntryObj["duplicate_offset"].AsInt64();
		Entry.SerialSize			= EntryObj["size"].AsInt64();
		Entry.Flags					= EntryObj["flags"].AsUInt32();
		Entry.CookedIndex			= FBulkDataCookedIndex(static_cast<FBulkDataCookedIndex::ValueType>(EntryObj["cooked_index"].AsUInt32()));
	}
}

static void ParseBulkDataSegments(
	FCbFieldView Field,
	TArray<FBulkDataSegment>& Out)
{
	if (!Field.HasValue())
	{
		return;
	}
	FCbArrayView Array = Field.AsArrayView();
	Out.Reserve(Array.Num());
	for (FCbFieldView SegField : Array)
	{
		FCbObjectView		SegObj		= SegField.AsObjectView();
		FBulkDataSegment&	Segment		= Out.AddDefaulted_GetRef();
		SetChunkIdFromField(SegObj["id"], Segment.ChunkId);
		Segment.Offset	= SegObj["offset"].AsUInt64();
		Segment.Size	= SegObj["size"].AsUInt64();
		Segment.UfsPath	= FString(SegObj["ufs"].AsString());
	}
}

} // namespace anonymous

TIoStatusOr<FChunkAssignment> FChunkAssignment::FromOplog(const FString& ProjectId, const FString& OplogId)
{
	if (ProjectId.IsEmpty() || OplogId.IsEmpty())
	{
		return FIoStatusBuilder(EIoErrorCode::InvalidParameter)
			<< TEXT("ProjectId and OplogId are both required (got '") << ProjectId << TEXT("'/'") << OplogId << TEXT("')");
	}

	FZenStoreHttpClient ZenStoreClient;
	ZenStoreClient.InitializeReadOnly(ProjectId, OplogId);
	if (!ZenStoreClient.IsConnected())
	{
		return FIoStatusBuilder(EIoErrorCode::NotFound)
			<< TEXT("Failed to connect to Zen for ") << ProjectId << TEXT(".") << OplogId;
	}

	TIoStatusOr<FCbObject> OplogStatus = ZenStoreClient.GetOplog().Get();
	if (!OplogStatus.IsOk())
	{
		return FIoStatusBuilder(EIoErrorCode::ReadError)
			<< TEXT("Failed to fetch oplog from ") << ProjectId << TEXT(".") << OplogId
			<< TEXT(": ") << OplogStatus.Status().ToString();
	}
	FCbObject OplogObject = OplogStatus.ConsumeValueOrDie();

	return ParseFromOplog(OplogObject, ZenStoreClient);
}

TIoStatusOr<FChunkAssignment> FChunkAssignment::ParseFromOplog(const FCbObject& OplogObject, UE::FZenStoreHttpClient& ZenClient)
{
	FIoHash ChunkAssignmentAttachmentHash;
	if (!TryFindChunkAssignmentAttachmentHash(OplogObject, ChunkAssignmentAttachmentHash))
	{
		return FIoStatusBuilder(EIoErrorCode::NotFound)
			<< TEXT("'ChunkAssignment' op not found");
	}

	// ReadChunk transparently downloads + decompresses; the returned FIoBuffer contains the raw CbObject bytes.
	TIoStatusOr<FIoBuffer> ChunkResult = ZenClient.ReadChunk(ChunkAssignmentAttachmentHash);
	if (!ChunkResult.IsOk())
	{
		return FIoStatusBuilder(EIoErrorCode::ReadError)
			<< TEXT("Failed to read ChunkAssignment attachment ") << LexToString(ChunkAssignmentAttachmentHash)
			<< TEXT(": ") << ChunkResult.Status().ToString();
	}

	FIoBuffer PayloadBuffer = ChunkResult.ConsumeValueOrDie();
	FCbObject Payload(FSharedBuffer::MakeView(PayloadBuffer.GetData(), PayloadBuffer.GetSize()));

	FChunkAssignment Out;
	FromCbObject(Payload, Out);

	return Out;
}

IOSTOREUTILITIES_API bool FChunkAssignment::FromCbObject(const FCbObject& AssignmentOp, FChunkAssignment& OutAssignment)
{
	for (FCbFieldView ChunkField : AssignmentOp["chunks"].AsArrayView())
	{
		FCbObjectView		ChunkObj = ChunkField.AsObjectView();
		FContainerChunk& Container = OutAssignment.Containers.AddDefaulted_GetRef();

		Container.ContainerChunkId = ChunkObj["id"].AsUInt32(MAX_uint32);
		Container.Name = FString(ChunkObj["name"].AsString());
		if (Container.Name.IsEmpty() && Container.ContainerChunkId != MAX_uint32)
		{
			// Fall back to "pakchunk<id>" when only the numeric chunk id was emitted.
			Container.Name = FString::Printf(TEXT("pakchunk%u"), Container.ContainerChunkId);
		}
		Container.EncryptionKeyGuid = FString(ChunkObj["encguid"].AsString());
		Container.Path = FString(ChunkObj["path"].AsString());
		Container.bOnDemand = ChunkObj["ondemand"].AsBool(false);
		Container.bSigned = ChunkObj["signed"].AsBool(false);
		Container.bEncryptIndex = ChunkObj["encrypt_index"].AsBool(false);

		for (FCbFieldView FileField : ChunkObj["files"].AsArrayView())
		{
			FCbObjectView			FileObj = FileField.AsObjectView();
			FContainerChunkFile& File = Container.Files.AddDefaulted_GetRef();

			// Every field is self-describing on the wire — read it directly, no oplog resolve.
			SetChunkIdFromField(FileObj["id"], File.ChunkId);
			File.PackageName	= FString(FileObj["pkg"].AsString());
			File.UfsPath		= FString(FileObj["ufs"].AsString());
			File.FilePath		= FString(FileObj["path"].AsString());
			File.Size			= FileObj["size"].AsUInt64(0);

			File.bCompress		= !FileObj["uncompressed"].AsBool(false);
			File.bEncrypt		= FileObj["encrypt"].AsBool(false);
			File.bRehydrate		= FileObj["rehydrate"].AsBool(false);

			ParseBulkDataMap(FileObj["bulk_data_map"], File.BulkDataMap);
			ParseBulkDataSegments(FileObj["bulk_data_segments"], File.BulkDataSegments);
		}
	}

	UE_LOGF(LogIoStoreChunkAssignment, Display,
		"FromCbObject: read %d container(s) from oplog",
		OutAssignment.Containers.Num());

	return true;
}

} // namespace UE::IoStore::Private
