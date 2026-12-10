// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IVisualLoggerProvider.h"
#include "Common/ProviderLock.h"
#include "Model/PointTimeline.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Templates/SharedPointer.h"
#include "VisualLogger/VisualLoggerTypes.h"

namespace TraceServices
{
class IAnalysisSession;
extern thread_local FProviderLock::FThreadLocalState GVisualLoggerProviderLockState;
}

struct FVLogTimelineSettings
{
	enum
	{
		EventsPerPage = 4096
	};
};

struct FVLogEntry
{
	uint32 EntryID = INDEX_NONE;
	uint32 Size = 0;
	uint64 OwnerID = INDEX_NONE;
	double RecordingTime = 0;
	double RecordingWorldTime = 0;
	TArray<uint8> Data;
};

class FVisualLoggerProvider : public IVisualLoggerProvider
{
public:
	static FName ProviderName;

	explicit FVisualLoggerProvider(TraceServices::IAnalysisSession& InSession);

	//~ Begin IProvider (read lock)
	virtual void BeginRead() const override
	{
		Lock.BeginRead(TraceServices::GVisualLoggerProviderLockState);
	}
	virtual void EndRead() const override
	{
		Lock.EndRead(TraceServices::GVisualLoggerProviderLockState);
	}
	virtual void ReadAccessCheck() const override
	{
		Lock.ReadAccessCheck(TraceServices::GVisualLoggerProviderLockState);
	}
	//~ End IProvider (read lock)

	//~ Begin IEditableProvider (write lock)
	virtual void BeginEdit() const override
	{
		Lock.BeginWrite(TraceServices::GVisualLoggerProviderLockState);
	}
	virtual void EndEdit() const override
	{
		Lock.EndWrite(TraceServices::GVisualLoggerProviderLockState);
	}
	virtual void EditAccessCheck() const override
	{
		Lock.WriteAccessCheck(TraceServices::GVisualLoggerProviderLockState);
	}
	//~ End IEditableProvider (write lock)

	//~ Begin IVisualLoggerProvider interface
	virtual bool ReadVisualLogEntryTimeline(uint64 InObjectId, TFunctionRef<void(const VisualLogEntryTimeline&)> Callback) const override;
	virtual void ReadVisualLogEntryTimelines(TFunctionRef<TraceServices::EEventEnumerate(const VisualLogEntryTimeline&)> Callback) const override;
	virtual void EnumerateCategories(TFunctionRef<void(const FName&)> Callback) const override;
	//~ End IVisualLoggerProvider interface

	/** Add an object event message. Takes the entry by rvalue so it can be moved into the timeline without copying its TArray members. */
	void AppendVisualLogEntry(uint64 InObjectId, double InTime, FVisualLogEntry&& Entry);

	/** Deserialize a single-event payload straight into the timeline, skipping the chunk-reassembly pathway. */
	void AppendVisualLogEntryFromTraceData(uint64 InObjectId, double InTime, double InWorldTime, TArrayView<const uint8> InSerializedEntry);

	FVLogEntry& AddLogEntry();
	void AddLogEntryChunk(uint32 ID, uint32 ChunkNum, uint16 Size, const TArrayView<const uint8>& ChunkData);

private:
	mutable TraceServices::FProviderLock Lock;
	TraceServices::IAnalysisSession& Session;

	TArray<FVLogEntry> LogEntries;
	TMap<uint64, uint32> ObjectIdToLogEntryTimelines;
	TArray<TSharedRef<TraceServices::TPointTimeline<FVisualLogEntry, FVLogTimelineSettings>>> LogEntryTimelines;
	/** Ordered list of categories for deterministic menu iteration. Mirrors CategorySet. */
	TArray<FName> Categories;
	/** Fast-path uniqueness check for category insertion; replaces TArray::AddUnique linear scan per line/shape. */
	TSet<FName> CategorySet;
};
