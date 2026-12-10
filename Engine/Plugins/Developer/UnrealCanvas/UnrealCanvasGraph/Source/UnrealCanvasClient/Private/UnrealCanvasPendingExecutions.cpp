// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasPendingExecutions.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasBoardEdits.h"
#include "UnrealCanvasJsonRead.h"

namespace UnrealCanvasPendingExecutions
{

const TCHAR* const ParamKey = TEXT("_pendingExecutions");

namespace
{
	const TCHAR* const FieldExecutionId = TEXT("executionId");
	const TCHAR* const FieldFingerprint = TEXT("fingerprint");
	const TCHAR* const FieldInnerNodeId = TEXT("innerNodeId");

	TSharedPtr<FJsonObject> ParamsOf(const TSharedPtr<FJsonObject>& NodeJson)
	{
		const TSharedPtr<FJsonObject>* Params = nullptr;
		if (NodeJson.IsValid() && NodeJson->TryGetObjectField(TEXT("params"), Params) && Params)
		{
			return *Params;
		}
		return nullptr;
	}

	/** One entry as the web writes it. `innerNodeId` is emitted even when it equals the marker's own
	 *  node, because a reader keying off its presence is reading the shared contract, not ours. */
	TSharedPtr<FJsonValue> EntryToJson(const FEntry& Entry)
	{
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(FieldExecutionId, Entry.ExecutionId);
		Object->SetStringField(FieldFingerprint, Entry.Fingerprint);
		Object->SetStringField(FieldInnerNodeId, Entry.InnerNodeId);
		return MakeShared<FJsonValueObject>(Object);
	}

	TSharedPtr<FJsonValue> EntriesToJson(const TArray<FEntry>& Entries)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		Values.Reserve(Entries.Num());
		for (const FEntry& Entry : Entries)
		{
			Values.Add(EntryToJson(Entry));
		}
		return MakeShared<FJsonValueArray>(Values);
	}

	/** Read, mutate, write -- the shape both Record and Clear need. Returns whether the document
	 *  changed, and leaves the equality decision to `SetNodeParam` so "did anything change?" is
	 *  answered in exactly one place for this param as for every other one. */
	bool Write(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const TArray<FEntry>& Entries)
	{
		// An empty array removes the key rather than storing `[]`; see the header.
		const TSharedPtr<FJsonValue> Value = Entries.IsEmpty() ? nullptr : EntriesToJson(Entries);
		return UnrealCanvasBoardEdits::SetNodeParam(Doc, NodeId, ParamKey, Value);
	}
}

TArray<FEntry> Read(const TSharedPtr<FJsonObject>& NodeJson)
{
	TArray<FEntry> Out;

	const TSharedPtr<FJsonObject> Params = ParamsOf(NodeJson);
	for (const TSharedPtr<FJsonObject>& Object : UnrealCanvasJson::ReadObjectArray(Params, ParamKey))
	{
		FEntry Entry;
		Entry.ExecutionId = UnrealCanvasJson::ReadString(Object, FieldExecutionId);
		Entry.Fingerprint = UnrealCanvasJson::ReadString(Object, FieldFingerprint);
		Entry.InnerNodeId = UnrealCanvasJson::ReadString(Object, FieldInnerNodeId);

		// An entry with no execution id names nothing and can never be matched against a summary, so it
		// is not a claim -- carrying it would only let it be rewritten back out on the next Record.
		if (!Entry.ExecutionId.IsEmpty())
		{
			Out.Add(MoveTemp(Entry));
		}
	}

	return Out;
}

const FEntry* Find(const TArray<FEntry>& Entries, const FString& ExecutionId)
{
	if (ExecutionId.IsEmpty())
	{
		return nullptr;
	}
	return Entries.FindByPredicate([&ExecutionId](const FEntry& Entry)
	{
		return Entry.ExecutionId.Equals(ExecutionId, ESearchCase::CaseSensitive);
	});
}

bool Record(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const FEntry& Entry)
{
	if (!Doc.IsLoaded() || NodeId.IsEmpty() || Entry.ExecutionId.IsEmpty())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
	if (!Node.IsValid())
	{
		return false;
	}

	TArray<FEntry> Entries = Read(Node);
	if (Find(Entries, Entry.ExecutionId))
	{
		return false;
	}

	Entries.Add(Entry);
	return Write(Doc, NodeId, Entries);
}

bool Clear(FUnrealCanvasBoardDoc& Doc, const FString& NodeId, const FString& ExecutionId)
{
	if (!Doc.IsLoaded() || NodeId.IsEmpty() || ExecutionId.IsEmpty())
	{
		return false;
	}

	const TSharedPtr<FJsonObject> Node = Doc.FindNodeById(NodeId);
	if (!Node.IsValid())
	{
		return false;
	}

	TArray<FEntry> Entries = Read(Node);
	const int32 Removed = Entries.RemoveAll([&ExecutionId](const FEntry& Entry)
	{
		return Entry.ExecutionId.Equals(ExecutionId, ESearchCase::CaseSensitive);
	});
	if (Removed == 0)
	{
		// Nothing named this execution. Not an error: the marker may already have been cleared by a
		// retry, or written by a client that never got to save.
		return false;
	}

	return Write(Doc, NodeId, Entries);
}

}
