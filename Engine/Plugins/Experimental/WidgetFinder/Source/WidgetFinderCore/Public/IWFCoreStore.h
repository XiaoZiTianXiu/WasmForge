// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "WFCoreRecord.h"
#include "WFCoreTypes.h"

namespace UE::WidgetFinder
{
	/**
	 * Abstract storage backend, created by FBackendRegistry. Game thread only unless a concrete backend says otherwise.
	 *
	 * Backends only store and return whole rows: selecting among them is the query engine's job, a C++ pass
	 * over the returned records, so no backend has to translate the query grammar.
	 */
	class IStore
	{
	public:
		virtual ~IStore() = default;

		/** Open the backing store and prepare it for use. Returns false on failure. */
		virtual bool Open() = 0;

		/** Close the store and release its resources. */
		virtual void Close() = 0;

		/** Is the store open and ready? */
		virtual bool IsOpen() const = 0;

		/** Wrap a batch of upserts in a single transaction for throughput. */
		virtual void BeginTransaction() = 0;
		virtual void CommitTransaction() = 0;

		/** Insert or update a widget row, and replace its meta. */
		virtual void UpsertWidget(const FRecord& Record) = 0;

		/** Remove a widget row and its meta by stable id, when a widget dies. */
		virtual void DeleteWidget(FWidgetId StableId) = 0;

		/** Empty the store, for a full re-prime. */
		virtual void ClearAll() = 0;

		/**
		 * Every record, in display order: by selector path, which is unique, so the order is total and a row
		 * never shifts against its neighbours between queries. Being a path, it also sorts each widget under
		 * its parent and groups a window's contents together, the window title being the root segment.
		 *
		 * bLoadMeta false leaves the per-record meta empty for hot-path callers, who fill it later per record
		 * with LoadMetaInto.
		 */
		virtual void QueryRows(TArray<FRecordPtr>& OutRows, bool bLoadMeta = true) const = 0;

		/**
		 * One record by stable id, false when no such row is stored. For refreshing a row already in hand,
		 * where reading the whole store to find it again would dominate.
		 */
		virtual bool QueryRow(FWidgetId StableId, FRecord& OutRecord, bool bLoadMeta = true) const = 0;

		/** Load all meta key/value pairs for a single record, to fill meta lazily on demand. */
		virtual void LoadMetaInto(FRecord& Record) const = 0;

		/** Every stable id in the store, in no particular order, for orphan reconciliation. */
		virtual void QueryAllIds(TArray<FWidgetId>& OutIds) const = 0;

		/** Total widget row count. */
		virtual int32 GetWidgetCount() const = 0;
	};
}
