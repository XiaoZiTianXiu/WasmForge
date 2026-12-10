// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WFSQLiteDB.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "SQLiteDatabase.h"
#include "SQLitePreparedStatement.h"
#include "SQLiteTypes.h"
#include "WFSQLiteLog.h"

namespace UE::WidgetFinderSQLite::Private
{
	namespace DB
	{
		// stable_id is INTEGER PRIMARY KEY, so it aliases SQLite's rowid: lookups hit the built-in index and
		// compare a number, where TEXT compared a 16-character string.
		static const TCHAR* SchemaWidgets =
			TEXT("CREATE TABLE IF NOT EXISTS widgets (")
			TEXT("stable_id INTEGER PRIMARY KEY, parent_id INTEGER, window_title TEXT, ")
			TEXT("type TEXT, name TEXT, path TEXT, source TEXT, ")
			TEXT("visible INTEGER, enabled INTEGER, hovered INTEGER, focused INTEGER, detached INTEGER, focusable INTEGER, hoverable INTEGER, has_custom_nav INTEGER, ")
			TEXT("depth INTEGER, sibling_index INTEGER, type_index INTEGER, pos_x REAL, pos_y REAL, size_x REAL, size_y REAL, abs_size_x REAL, abs_size_y REAL, last_seen_frame INTEGER);");

		static const TCHAR* SchemaTypeIndex =
			TEXT("CREATE INDEX IF NOT EXISTS idx_widgets_type ON widgets(type);");

		static const TCHAR* SchemaParentIndex =
			TEXT("CREATE INDEX IF NOT EXISTS idx_widgets_parent ON widgets(parent_id);");

		// Serves the reads ORDER BY as an index walk instead of sorting the whole store per query.
		// Cheap to maintain: stable_id is the hash of path, so a row's path never changes under it.
		static const TCHAR* SchemaPathIndex =
			TEXT("CREATE INDEX IF NOT EXISTS idx_widgets_path ON widgets(path);");

		static const TCHAR* SchemaMeta =
			TEXT("CREATE TABLE IF NOT EXISTS widget_meta (")
			TEXT("stable_id INTEGER, key TEXT, value TEXT, PRIMARY KEY(stable_id, key));");

		static const TCHAR* UpsertSql =
			TEXT("INSERT INTO widgets (stable_id, parent_id, window_title, type, name, path, source, ")
			TEXT("visible, enabled, hovered, focused, detached, focusable, hoverable, has_custom_nav, depth, sibling_index, type_index, pos_x, pos_y, size_x, size_y, abs_size_x, abs_size_y, last_seen_frame) ")
			TEXT("VALUES (:stable_id, :parent_id, :window_title, :type, :name, :path, :source, ")
			TEXT(":visible, :enabled, :hovered, :focused, :detached, :focusable, :hoverable, :has_custom_nav, :depth, :sibling_index, :type_index, :pos_x, :pos_y, :size_x, :size_y, :abs_size_x, :abs_size_y, :last_seen_frame) ")
			TEXT("ON CONFLICT(stable_id) DO UPDATE SET ")
			TEXT("parent_id=excluded.parent_id, window_title=excluded.window_title, type=excluded.type, name=excluded.name, path=excluded.path, source=excluded.source, ")
			TEXT("visible=excluded.visible, enabled=excluded.enabled, hovered=excluded.hovered, focused=excluded.focused, detached=excluded.detached, focusable=excluded.focusable, hoverable=excluded.hoverable, ")
			TEXT("has_custom_nav=excluded.has_custom_nav, depth=excluded.depth, sibling_index=excluded.sibling_index, type_index=excluded.type_index, pos_x=excluded.pos_x, pos_y=excluded.pos_y, ")
			TEXT("size_x=excluded.size_x, size_y=excluded.size_y, abs_size_x=excluded.abs_size_x, abs_size_y=excluded.abs_size_y, last_seen_frame=excluded.last_seen_frame;");

		static const TCHAR* SelectColumns =
			TEXT("stable_id, parent_id, window_title, type, name, path, source, ")
			TEXT("visible, enabled, hovered, focused, detached, focusable, hoverable, has_custom_nav, depth, sibling_index, type_index, pos_x, pos_y, size_x, size_y, abs_size_x, abs_size_y, last_seen_frame");

		// Reused on every flush: compiled once, re-bound per call.
		static const TCHAR* DeleteWidgetSql = TEXT("DELETE FROM widgets WHERE stable_id = :stable_id;");
		static const TCHAR* DeleteMetaSql = TEXT("DELETE FROM widget_meta WHERE stable_id = :stable_id;");
		static const TCHAR* InsertMetaSql = TEXT("INSERT OR REPLACE INTO widget_meta (stable_id, key, value) VALUES (:stable_id, :key, :value);");
		static const TCHAR* LoadMetaSql = TEXT("SELECT key, value FROM widget_meta WHERE stable_id = :stable_id;");
		static const TCHAR* SelectAllMetaSql = TEXT("SELECT stable_id, key, value FROM widget_meta;");

		/** Read one row of SelectColumns into a record. Shared by the whole-store and single-row reads. */
		static void ReadRecord(const FSQLitePreparedStatement& Statement, WidgetFinder::FRecord& OutRecord)
		{
			Statement.GetColumnValueByName(TEXT("stable_id"), OutRecord.StableId.Value);
			Statement.GetColumnValueByName(TEXT("parent_id"), OutRecord.ParentId.Value);
			Statement.GetColumnValueByName(TEXT("window_title"), OutRecord.WindowTitle);
			Statement.GetColumnValueByName(TEXT("type"), OutRecord.Type);
			Statement.GetColumnValueByName(TEXT("name"), OutRecord.Name);
			Statement.GetColumnValueByName(TEXT("path"), OutRecord.Path);
			Statement.GetColumnValueByName(TEXT("source"), OutRecord.SourceLocation);

			int32 FlagValue = 0;
			Statement.GetColumnValueByName(TEXT("visible"), FlagValue);
			OutRecord.bVisible = FlagValue != 0;
			Statement.GetColumnValueByName(TEXT("enabled"), FlagValue);
			OutRecord.bEnabled = FlagValue != 0;
			Statement.GetColumnValueByName(TEXT("hovered"), FlagValue);
			OutRecord.bHovered = FlagValue != 0;
			Statement.GetColumnValueByName(TEXT("focused"), FlagValue);
			OutRecord.bFocused = FlagValue != 0;
			Statement.GetColumnValueByName(TEXT("detached"), FlagValue);
			OutRecord.bDetached = FlagValue != 0;
			Statement.GetColumnValueByName(TEXT("focusable"), FlagValue);
			OutRecord.bFocusable = FlagValue != 0;
			Statement.GetColumnValueByName(TEXT("hoverable"), FlagValue);
			OutRecord.bHoverable = FlagValue != 0;
			Statement.GetColumnValueByName(TEXT("has_custom_nav"), FlagValue);
			OutRecord.bHasCustomNav = FlagValue != 0;

			Statement.GetColumnValueByName(TEXT("depth"), OutRecord.Depth);
			Statement.GetColumnValueByName(TEXT("sibling_index"), OutRecord.SiblingIndex);
			Statement.GetColumnValueByName(TEXT("type_index"), OutRecord.TypeIndex);
			Statement.GetColumnValueByName(TEXT("pos_x"), OutRecord.PosX);
			Statement.GetColumnValueByName(TEXT("pos_y"), OutRecord.PosY);
			Statement.GetColumnValueByName(TEXT("size_x"), OutRecord.SizeX);
			Statement.GetColumnValueByName(TEXT("size_y"), OutRecord.SizeY);
			Statement.GetColumnValueByName(TEXT("abs_size_x"), OutRecord.AbsSizeX);
			Statement.GetColumnValueByName(TEXT("abs_size_y"), OutRecord.AbsSizeY);
			Statement.GetColumnValueByName(TEXT("last_seen_frame"), OutRecord.LastSeenFrame);
		}
	}

	FSQLiteDB::FSQLiteDB() = default;

	FSQLiteDB::~FSQLiteDB()
	{
		Close();
	}

	bool FSQLiteDB::Open()
	{
		using namespace DB;

		// Reopening must not leave statements prepared against the previous database.
		Close();

		Database = MakeUnique<FSQLiteDatabase>();
		if (!Database->Open(TEXT(":memory:"), ESQLiteDatabaseOpenMode::ReadWriteCreate))
		{
			UE_LOGF(LogWidgetFinderSQLite, Error, "Failed to open in-memory SQLite database: %ls", *Database->GetLastError());
			Database.Reset();
			return false;
		}

		const TCHAR* Statements[] = { SchemaWidgets, SchemaTypeIndex, SchemaParentIndex, SchemaPathIndex, SchemaMeta };
		for (const TCHAR* Statement : Statements)
		{
			if (!Database->Execute(Statement))
			{
				UE_LOGF(LogWidgetFinderSQLite, Error, "Failed to create schema: %ls", *Database->GetLastError());
				Close();
				return false;
			}
		}

		if (!PrepareStatements())
		{
			UE_LOGF(LogWidgetFinderSQLite, Error, "Failed to prepare statements: %ls", *Database->GetLastError());
			Close();
			return false;
		}

		return true;
	}

	bool FSQLiteDB::PrepareStatements()
	{
		using namespace DB;

		const ESQLitePreparedStatementFlags Flags = ESQLitePreparedStatementFlags::Persistent;
		UpsertStatement = MakeUnique<FSQLitePreparedStatement>(*Database, UpsertSql, Flags);
		DeleteWidgetStatement = MakeUnique<FSQLitePreparedStatement>(*Database, DeleteWidgetSql, Flags);
		DeleteMetaStatement = MakeUnique<FSQLitePreparedStatement>(*Database, DeleteMetaSql, Flags);
		InsertMetaStatement = MakeUnique<FSQLitePreparedStatement>(*Database, InsertMetaSql, Flags);
		LoadMetaStatement = MakeUnique<FSQLitePreparedStatement>(*Database, LoadMetaSql, Flags);
		SelectAllMetaStatement = MakeUnique<FSQLitePreparedStatement>(*Database, SelectAllMetaSql, Flags);

		// One row and the whole store select the same columns, so a record reads back identically either way.
		const FString SelectRowSql = FString::Printf(
			TEXT("SELECT %s FROM widgets WHERE stable_id = :stable_id;"), SelectColumns);
		SelectRowStatement = MakeUnique<FSQLitePreparedStatement>(*Database, *SelectRowSql, Flags);

		const FString SelectAllSql = FString::Printf(
			TEXT("SELECT %s FROM widgets ORDER BY path;"), SelectColumns);
		SelectAllStatement = MakeUnique<FSQLitePreparedStatement>(*Database, *SelectAllSql, Flags);

		return UpsertStatement->IsValid() && DeleteWidgetStatement->IsValid() && DeleteMetaStatement->IsValid()
			&& InsertMetaStatement->IsValid() && LoadMetaStatement->IsValid() && SelectAllMetaStatement->IsValid()
			&& SelectRowStatement->IsValid() && SelectAllStatement->IsValid();
	}

	void FSQLiteDB::ReleaseStatements()
	{
		// Statements must be finalized before their database is closed.
		UpsertStatement.Reset();
		DeleteWidgetStatement.Reset();
		DeleteMetaStatement.Reset();
		InsertMetaStatement.Reset();
		LoadMetaStatement.Reset();
		SelectAllMetaStatement.Reset();
		SelectRowStatement.Reset();
		SelectAllStatement.Reset();
	}

	void FSQLiteDB::Close()
	{
		ReleaseStatements();
		if (Database.IsValid())
		{
			Database->Close();
			Database.Reset();
		}
	}

	bool FSQLiteDB::IsOpen() const
	{
		return Database.IsValid() && Database->IsValid();
	}

	void FSQLiteDB::BeginTransaction()
	{
		if (IsOpen() && !Database->Execute(TEXT("BEGIN TRANSACTION;")))
		{
			UE_LOGF(LogWidgetFinderSQLite, Warning, "BEGIN TRANSACTION failed: %ls", *Database->GetLastError());
		}
	}

	void FSQLiteDB::CommitTransaction()
	{
		if (IsOpen() && !Database->Execute(TEXT("COMMIT;")))
		{
			UE_LOGF(LogWidgetFinderSQLite, Warning, "COMMIT failed: %ls", *Database->GetLastError());
		}
	}

	void FSQLiteDB::UpsertWidget(const WidgetFinder::FRecord& Record)
	{
		if (!IsOpen())
		{
			return;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FSQLiteDB::UpsertWidget);

		// ClearBindings drops the prior row's values, so a stale bind cannot leak into this one.
		UpsertStatement->Reset();
		UpsertStatement->ClearBindings();

		UpsertStatement->SetBindingValueByName(TEXT(":stable_id"), Record.StableId.Value);
		UpsertStatement->SetBindingValueByName(TEXT(":parent_id"), Record.ParentId.Value);
		UpsertStatement->SetBindingValueByName(TEXT(":window_title"), Record.WindowTitle);
		UpsertStatement->SetBindingValueByName(TEXT(":type"), Record.Type);
		UpsertStatement->SetBindingValueByName(TEXT(":name"), Record.Name);
		UpsertStatement->SetBindingValueByName(TEXT(":path"), Record.Path);
		UpsertStatement->SetBindingValueByName(TEXT(":source"), Record.SourceLocation);
		UpsertStatement->SetBindingValueByName(TEXT(":visible"), Record.bVisible ? 1 : 0);
		UpsertStatement->SetBindingValueByName(TEXT(":enabled"), Record.bEnabled ? 1 : 0);
		UpsertStatement->SetBindingValueByName(TEXT(":hovered"), Record.bHovered ? 1 : 0);
		UpsertStatement->SetBindingValueByName(TEXT(":focused"), Record.bFocused ? 1 : 0);
		UpsertStatement->SetBindingValueByName(TEXT(":detached"), Record.bDetached ? 1 : 0);
		UpsertStatement->SetBindingValueByName(TEXT(":focusable"), Record.bFocusable ? 1 : 0);
		UpsertStatement->SetBindingValueByName(TEXT(":hoverable"), Record.bHoverable ? 1 : 0);
		UpsertStatement->SetBindingValueByName(TEXT(":has_custom_nav"), Record.bHasCustomNav ? 1 : 0);
		UpsertStatement->SetBindingValueByName(TEXT(":depth"), Record.Depth);
		UpsertStatement->SetBindingValueByName(TEXT(":sibling_index"), Record.SiblingIndex);
		UpsertStatement->SetBindingValueByName(TEXT(":type_index"), Record.TypeIndex);
		UpsertStatement->SetBindingValueByName(TEXT(":pos_x"), Record.PosX);
		UpsertStatement->SetBindingValueByName(TEXT(":pos_y"), Record.PosY);
		UpsertStatement->SetBindingValueByName(TEXT(":size_x"), Record.SizeX);
		UpsertStatement->SetBindingValueByName(TEXT(":size_y"), Record.SizeY);
		UpsertStatement->SetBindingValueByName(TEXT(":abs_size_x"), Record.AbsSizeX);
		UpsertStatement->SetBindingValueByName(TEXT(":abs_size_y"), Record.AbsSizeY);
		UpsertStatement->SetBindingValueByName(TEXT(":last_seen_frame"), Record.LastSeenFrame);

		if (!UpsertStatement->Execute())
		{
			UE_LOGF(LogWidgetFinderSQLite, Verbose, "Upsert failed for %ls: %ls", *Record.StableId.ToString(), *Database->GetLastError());
			return;
		}

		// Replace this widget's meta rows so stale trait values don't linger.
		DeleteMetaStatement->Reset();
		DeleteMetaStatement->ClearBindings();
		DeleteMetaStatement->SetBindingValueByName(TEXT(":stable_id"), Record.StableId.Value);
		DeleteMetaStatement->Execute();

		for (const TPair<FName, FString>& Pair : Record.Meta)
		{
			InsertMetaStatement->Reset();
			InsertMetaStatement->ClearBindings();
			InsertMetaStatement->SetBindingValueByName(TEXT(":stable_id"), Record.StableId.Value);
			InsertMetaStatement->SetBindingValueByName(TEXT(":key"), Pair.Key);
			InsertMetaStatement->SetBindingValueByName(TEXT(":value"), Pair.Value);
			InsertMetaStatement->Execute();
		}
	}

	void FSQLiteDB::DeleteWidget(WidgetFinder::FWidgetId StableId)
	{
		if (!IsOpen())
		{
			return;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FSQLiteDB::DeleteWidget);

		DeleteWidgetStatement->Reset();
		DeleteWidgetStatement->ClearBindings();
		DeleteWidgetStatement->SetBindingValueByName(TEXT(":stable_id"), StableId.Value);
		DeleteWidgetStatement->Execute();

		DeleteMetaStatement->Reset();
		DeleteMetaStatement->ClearBindings();
		DeleteMetaStatement->SetBindingValueByName(TEXT(":stable_id"), StableId.Value);
		DeleteMetaStatement->Execute();
	}

	void FSQLiteDB::ClearAll()
	{
		if (!IsOpen())
		{
			return;
		}
		if (!Database->Execute(TEXT("DELETE FROM widgets;")) || !Database->Execute(TEXT("DELETE FROM widget_meta;")))
		{
			UE_LOGF(LogWidgetFinderSQLite, Warning, "ClearAll failed: %ls", *Database->GetLastError());
		}
	}

	void FSQLiteDB::QueryRows(TArray<WidgetFinder::FRecordPtr>& OutRows, bool bLoadMeta) const
	{
		using namespace DB;
		using namespace UE::WidgetFinder;

		OutRows.Reset();
		if (!IsOpen())
		{
			return;
		}

		TRACE_CPUPROFILER_EVENT_SCOPE(WidgetFinder::FSQLiteDB::QueryRows);

		SelectAllStatement->Reset();
		SelectAllStatement->Execute([&OutRows](const FSQLitePreparedStatement& Statement) -> ESQLitePreparedStatementExecuteRowResult
		{
			const FRecordPtr Record = MakeShared<FRecord>();
			ReadRecord(Statement, *Record);
			OutRows.Add(Record);
			return ESQLitePreparedStatementExecuteRowResult::Continue;
		});

		// One query distributed by stable id, not a statement per row: per-row round-trips dominated the
		// whole-tree snapshot relationship queries take. Scanning widget_meta still dominates a list
		// refresh, which is why bLoadMeta can skip it.
		if (bLoadMeta && !OutRows.IsEmpty())
		{
			TMap<FWidgetId, FRecord*> RecordsById;
			RecordsById.Reserve(OutRows.Num());
			for (FRecordPtr& Record : OutRows)
			{
				RecordsById.Add(Record->StableId, Record.Get());
			}

			SelectAllMetaStatement->Reset();
			SelectAllMetaStatement->Execute(
				[&RecordsById](const FSQLitePreparedStatement& Statement) -> ESQLitePreparedStatementExecuteRowResult
			{
				FWidgetId Id;
				Statement.GetColumnValueByName(TEXT("stable_id"), Id.Value);
				if (FRecord** Found = RecordsById.Find(Id))
				{
					FName Key;
					FString Value;
					Statement.GetColumnValueByName(TEXT("key"), Key);
					Statement.GetColumnValueByName(TEXT("value"), Value);
					(*Found)->Meta.Emplace(Key, MoveTemp(Value));
				}
				return ESQLitePreparedStatementExecuteRowResult::Continue;
			});
		}
	}

	bool FSQLiteDB::QueryRow(WidgetFinder::FWidgetId StableId, WidgetFinder::FRecord& OutRecord, bool bLoadMeta) const
	{
		if (!IsOpen())
		{
			return false;
		}

		SelectRowStatement->Reset();
		SelectRowStatement->ClearBindings();
		SelectRowStatement->SetBindingValueByName(TEXT(":stable_id"), StableId.Value);

		bool bFound = false;
		SelectRowStatement->Execute([&OutRecord, &bFound](const FSQLitePreparedStatement& Statement) -> ESQLitePreparedStatementExecuteRowResult
		{
			DB::ReadRecord(Statement, OutRecord);
			bFound = true;
			return ESQLitePreparedStatementExecuteRowResult::Stop; // stable_id is the primary key, so at most one row
		});

		if (bFound && bLoadMeta)
		{
			LoadMetaInto(OutRecord);
		}
		return bFound;
	}

	void FSQLiteDB::LoadMetaInto(WidgetFinder::FRecord& Record) const
	{
		if (!IsOpen())
		{
			return;
		}

		// Replaced, not appended to: this loads *all* of a record's meta, so a second call on the same record
		// would otherwise duplicate every pair.
		Record.Meta.Reset();

		LoadMetaStatement->Reset();
		LoadMetaStatement->ClearBindings();
		LoadMetaStatement->SetBindingValueByName(TEXT(":stable_id"), Record.StableId.Value);
		LoadMetaStatement->Execute([&Record](const FSQLitePreparedStatement& InStatement) -> ESQLitePreparedStatementExecuteRowResult
		{
			FName Key;
			FString Value;
			InStatement.GetColumnValueByName(TEXT("key"), Key);
			InStatement.GetColumnValueByName(TEXT("value"), Value);
			Record.Meta.Emplace(Key, MoveTemp(Value));
			return ESQLitePreparedStatementExecuteRowResult::Continue;
		});
	}

	void FSQLiteDB::QueryAllIds(TArray<WidgetFinder::FWidgetId>& OutIds) const
	{
		using namespace UE::WidgetFinder;

		OutIds.Reset();
		if (!IsOpen())
		{
			return;
		}

		Database->Execute(TEXT("SELECT stable_id FROM widgets;"),
			[&OutIds](const FSQLitePreparedStatement& Statement) -> ESQLitePreparedStatementExecuteRowResult
		{
			FWidgetId Id;
			Statement.GetColumnValueByName(TEXT("stable_id"), Id.Value);
			OutIds.Add(Id);
			return ESQLitePreparedStatementExecuteRowResult::Continue;
		});
	}

	int32 FSQLiteDB::GetWidgetCount() const
	{
		if (!IsOpen())
		{
			return 0;
		}

		int32 Count = 0;
		Database->Execute(TEXT("SELECT COUNT(*) AS c FROM widgets;"),
			[&Count](const FSQLitePreparedStatement& Statement) -> ESQLitePreparedStatementExecuteRowResult
		{
			Statement.GetColumnValueByName(TEXT("c"), Count);
			return ESQLitePreparedStatementExecuteRowResult::Continue;
		});
		return Count;
	}
}
