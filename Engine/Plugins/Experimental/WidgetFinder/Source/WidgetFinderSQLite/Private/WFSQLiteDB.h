// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "IWFCoreStore.h"
#include "Templates/UniquePtr.h"
#include "WFCoreRecord.h"
#include "WFCoreTypes.h"

class FSQLiteDatabase;
class FSQLitePreparedStatement;

namespace UE::WidgetFinderSQLite::Private
{
	/**
	 * In-memory SQLite backend. Game thread only, not thread-safe.
	 *
	 * Owns one ":memory:" database with a `widgets` table and a key/value `widget_meta` table. Wrap each
	 * flush in BeginTransaction/CommitTransaction so its per-row upserts land as one commit.
	 *
	 * SQL never leaks past the IStore boundary: that interface only reads whole rows, and
	 * selection happens in the query engine above it.
	 */
	class FSQLiteDB final : public WidgetFinder::IStore
	{
	public:
		FSQLiteDB();
		virtual ~FSQLiteDB() override;

		FSQLiteDB(const FSQLiteDB&) = delete;
		FSQLiteDB& operator=(const FSQLiteDB&) = delete;

		//~ Begin IStore
		virtual bool Open() override;
		virtual void Close() override;
		virtual bool IsOpen() const override;

		virtual void BeginTransaction() override;
		virtual void CommitTransaction() override;

		virtual void UpsertWidget(const WidgetFinder::FRecord& Record) override;
		virtual void DeleteWidget(WidgetFinder::FWidgetId StableId) override;
		virtual void ClearAll() override;

		virtual void QueryRows(TArray<WidgetFinder::FRecordPtr>& OutRows, bool bLoadMeta = true) const override;
		virtual bool QueryRow(WidgetFinder::FWidgetId StableId, WidgetFinder::FRecord& OutRecord, bool bLoadMeta = true) const override;
		virtual void LoadMetaInto(WidgetFinder::FRecord& Record) const override;
		virtual void QueryAllIds(TArray<WidgetFinder::FWidgetId>& OutIds) const override;
		virtual int32 GetWidgetCount() const override;
		//~ End IStore

	private:
		/** Compile the reused per-widget statements once. Called by Open() after the schema exists. */
		bool PrepareStatements();

		/** Finalize the reused statements. Must run before the database is closed. */
		void ReleaseStatements();

		TUniquePtr<FSQLiteDatabase> Database;

		/**
		 * Statements reused on every flush or read, prepared once in Open() and re-bound per call rather than
		 * recompiled. Held by pointer so the forward-declared statement type stays incomplete here.
		 */
		TUniquePtr<FSQLitePreparedStatement> UpsertStatement;
		TUniquePtr<FSQLitePreparedStatement> DeleteWidgetStatement;
		TUniquePtr<FSQLitePreparedStatement> DeleteMetaStatement;
		TUniquePtr<FSQLitePreparedStatement> InsertMetaStatement;
		TUniquePtr<FSQLitePreparedStatement> LoadMetaStatement;
		TUniquePtr<FSQLitePreparedStatement> SelectAllMetaStatement;
		TUniquePtr<FSQLitePreparedStatement> SelectRowStatement;
		TUniquePtr<FSQLitePreparedStatement> SelectAllStatement;
	};
}
