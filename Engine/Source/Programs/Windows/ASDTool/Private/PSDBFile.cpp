// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PSDBFile.h"
#include "ASDToolCommands.h"  // LogASDTool
#include "ASDSqlUtils.h"      // SqlExec / SqlPrepare

#include "IncludeSQLite.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace ASDTool
{

//==================================================================================================
// PSDB schema -- copied verbatim from FortBRGPUTestbed PSDB via sqlite3 .schema (2026-05-27).
// Must stay byte-identical to what D3D12StateObjectCompiler emits or it refuses to read the
// resulting file.
//==================================================================================================

static const char* kPsdbSchemaSql =
	"CREATE TABLE app_id(id INTEGER PRIMARY KEY, exe_path TEXT, app_name TEXT, engine_name TEXT, app_version INTEGER, engine_version INTEGER, app_profile_version INTEGER);"
	"CREATE TABLE compiler_id(id INTEGER PRIMARY KEY, abi INTEGER, version INTEGER, family TEXT);"
	"CREATE TABLE groupkeys(keyid INTEGER PRIMARY KEY, key BLOB, version INTEGER);"
	"CREATE TABLE groups(groupkeyid INTEGER REFERENCES groupkeys(keyid) ON DELETE CASCADE, valuekeyid INTEGER);"
	"CREATE TABLE keys(keyid INTEGER PRIMARY KEY, key BLOB, last_accessed REAL);"
	"CREATE TABLE vals(keyid INTEGER REFERENCES keys(keyid) ON DELETE CASCADE, type INTEGER, value BLOB);"
	"CREATE UNIQUE INDEX groupkey_index ON groupkeys(key);"
	"CREATE UNIQUE INDEX key_index ON keys(key);"
	"CREATE INDEX lru ON keys(last_accessed DESC);"
	"CREATE UNIQUE INDEX value_index ON vals(keyid, type);";


//==================================================================================================
// SQLite header constants the D3D12 runtime requires to recognize a file as a PSDB.
// Extracted 2026-06-03 from a known-good PSDB produced by D3D12StateObjectCompiler.exe
// These are NOT exposed in the AgilitySDK public headers -- they are an undocumented runtime handshake. Re-verify after AgilitySDK upgrades
//==================================================================================================

inline constexpr int32 kPsdbSqliteApplicationId = -741266213;  // 0xD3D12CDB (signed-int reinterpretation)
inline constexpr int32 kPsdbSqliteUserVersion   = 5;


//==================================================================================================
// SQL backend
//==================================================================================================

static bool WritePSDBMetadataRowsSql(sqlite3* DB, const FPSDBMetadata& Meta)
{
	// compiler_id row -- single row, id=0.
	{
		sqlite3_stmt* Stmt = nullptr;
		if (!SqlPrepare(DB,
			"INSERT OR REPLACE INTO compiler_id (id, abi, version, family) VALUES (0, ?, ?, ?)",
			&Stmt))
		{
			return false;
		}
		sqlite3_bind_int64(Stmt, 1, (int64)Meta.Abi);
		sqlite3_bind_int64(Stmt, 2, (int64)Meta.CompilerVersion);
		const FTCHARToUTF8 FamilyUtf8(*Meta.Family);
		sqlite3_bind_text (Stmt, 3, FamilyUtf8.Get(), FamilyUtf8.Length(), SQLITE_TRANSIENT);
		const int32 Rc = sqlite3_step(Stmt);
		sqlite3_finalize(Stmt);
		if (Rc != SQLITE_DONE)
		{
			UE_LOG(LogASDTool, Error, TEXT("WritePSDBEntries(Sql): failed to insert compiler_id (rc=%d)"), Rc);
			return false;
		}
	}

	// app_id row -- single row, id=0.
	{
		sqlite3_stmt* Stmt = nullptr;
		if (!SqlPrepare(DB,
			"INSERT OR REPLACE INTO app_id "
			"(id, exe_path, app_name, engine_name, app_version, engine_version, app_profile_version) "
			"VALUES (0, ?, ?, ?, ?, ?, ?)",
			&Stmt))
		{
			return false;
		}
		const FTCHARToUTF8 ExeUtf8   (*Meta.ExePath);
		const FTCHARToUTF8 AppUtf8   (*Meta.AppName);
		const FTCHARToUTF8 EngineUtf8(*Meta.EngineName);
		sqlite3_bind_text (Stmt, 1, ExeUtf8.Get(),    ExeUtf8.Length(),    SQLITE_TRANSIENT);
		sqlite3_bind_text (Stmt, 2, AppUtf8.Get(),    AppUtf8.Length(),    SQLITE_TRANSIENT);
		sqlite3_bind_text (Stmt, 3, EngineUtf8.Get(), EngineUtf8.Length(), SQLITE_TRANSIENT);
		sqlite3_bind_int64(Stmt, 4, (int64)Meta.AppVersion);
		sqlite3_bind_int64(Stmt, 5, (int64)Meta.EngineVersion);
		sqlite3_bind_int64(Stmt, 6, (int64)Meta.AppProfileVersion);
		const int32 Rc = sqlite3_step(Stmt);
		sqlite3_finalize(Stmt);
		if (Rc != SQLITE_DONE)
		{
			UE_LOG(LogASDTool, Error, TEXT("WritePSDBEntries(Sql): failed to insert app_id (rc=%d)"), Rc);
			return false;
		}
	}

	return true;
}

static bool WritePSDBEntriesSql(
	const FString&              Path,
	const FPSDBMetadata&        Meta,
	TConstArrayView<FPSDBEntry> Entries)
{
	// Fresh-file write: delete any existing PSDB so a previous schema can't haunt this one.
	if (FPaths::FileExists(Path))
	{
		IFileManager::Get().Delete(*Path);
	}
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), /*Tree=*/true);

	sqlite3* DB = nullptr;
	if (sqlite3_open(TCHAR_TO_UTF8(*Path), &DB) != SQLITE_OK || !DB)
	{
		UE_LOG(LogASDTool, Error, TEXT("WritePSDBEntries(Sql): sqlite3_open failed for write: %ls"), *Path);
		if (DB) { sqlite3_close(DB); }
		return false;
	}
	ON_SCOPE_EXIT { sqlite3_close(DB); };

	// Match the IHV compiler -- async commits, no fsync per insert.
	SqlExec(DB, "PRAGMA synchronous = OFF");

	// D3D12 runtime PSDB-recognition handshake. Both must be set or the runtime refuses the
	// file (silently rejects it as "not a PSDB").
	SqlExec(DB, TCHAR_TO_UTF8(*FString::Printf(TEXT("PRAGMA user_version = %d"),   kPsdbSqliteUserVersion)));
	SqlExec(DB, TCHAR_TO_UTF8(*FString::Printf(TEXT("PRAGMA application_id = %d"), kPsdbSqliteApplicationId)));

	if (!SqlExec(DB, kPsdbSchemaSql))
	{
		return false;
	}

	if (!WritePSDBMetadataRowsSql(DB, Meta))
	{
		return false;
	}

	const double T0 = FPlatformTime::Seconds();

	// Per-PSO inserts in one transaction. INSERT OR IGNORE dedups the unique-indexed tables
	// (keys, groupkeys, vals); the groups table has no unique index, so callers must pass
	// distinct PSOs (DDC hits + worker shards are disjoint upstream). rowid is then looked up
	// by content key. ~7.5x faster than the IHV API write path on the testbed.
	if (!SqlExec(DB, "BEGIN TRANSACTION"))
	{
		UE_LOG(LogASDTool, Error, TEXT("WritePSDBEntries(Sql): BEGIN TRANSACTION failed for %ls"), *Path);
		return false;
	}

	sqlite3_stmt* StmtInsKey = nullptr;
	sqlite3_stmt* StmtInsVal = nullptr;
	sqlite3_stmt* StmtInsGK  = nullptr;
	sqlite3_stmt* StmtInsGrp = nullptr;
	sqlite3_stmt* StmtSelKey = nullptr;
	sqlite3_stmt* StmtSelGK  = nullptr;

	const bool bPrepared =
		SqlPrepare(DB, "INSERT OR IGNORE INTO keys (key, last_accessed) VALUES (?, ?)",            &StmtInsKey) &&
		SqlPrepare(DB, "INSERT OR IGNORE INTO vals (keyid, type, value) VALUES (?, ?, ?)",         &StmtInsVal) &&
		SqlPrepare(DB, "INSERT OR IGNORE INTO groupkeys (key, version) VALUES (?, ?)",             &StmtInsGK ) &&
		SqlPrepare(DB, "INSERT OR IGNORE INTO groups (groupkeyid, valuekeyid) VALUES (?, ?)",      &StmtInsGrp) &&
		SqlPrepare(DB, "SELECT keyid FROM keys WHERE key = ?",                                     &StmtSelKey) &&
		SqlPrepare(DB, "SELECT keyid FROM groupkeys WHERE key = ?",                                &StmtSelGK );

	bool bOk = bPrepared;

	// Step an INSERT statement and fold its result into bOk. INSERT OR IGNORE returns
	// SQLITE_DONE even when a row is ignored on a unique-constraint hit, so legitimate dedup
	// does not trip this -- only a real runtime error (e.g. SQLITE_FULL, SQLITE_IOERR) does.
	auto StepInsert = [&bOk](sqlite3_stmt* Stmt)
	{
		if (sqlite3_step(Stmt) != SQLITE_DONE)
		{
			bOk = false;
		}
	};

	if (bOk)
	{
		for (const FPSDBEntry& Pso : Entries)
		{
			TArray<int64, TInlineAllocator<4>> ValueKeyIds;
			ValueKeyIds.Reserve(Pso.ValueKeys.Num());

			for (int32 v = 0; v < Pso.ValueKeys.Num(); ++v)
			{
				sqlite3_reset(StmtInsKey);
				sqlite3_bind_blob  (StmtInsKey, 1, Pso.ValueKeys[v].GetData(), Pso.ValueKeys[v].Num(), SQLITE_STATIC);
				StepInsert(StmtInsKey);

				sqlite3_reset(StmtSelKey);
				sqlite3_bind_blob(StmtSelKey, 1, Pso.ValueKeys[v].GetData(), Pso.ValueKeys[v].Num(), SQLITE_STATIC);
				int64 KeyId = 0;
				if (sqlite3_step(StmtSelKey) == SQLITE_ROW)
				{
					KeyId = sqlite3_column_int64(StmtSelKey, 0);
				}
				ValueKeyIds.Add(KeyId);

				if (v < Pso.Values.Num() && v < Pso.Types.Num())
				{
					sqlite3_reset(StmtInsVal);
					sqlite3_bind_int64(StmtInsVal, 1, KeyId);
					sqlite3_bind_int  (StmtInsVal, 2, (int32)Pso.Types[v]);
					sqlite3_bind_blob (StmtInsVal, 3, Pso.Values[v].GetData(), Pso.Values[v].Num(), SQLITE_STATIC);
					StepInsert(StmtInsVal);
				}
			}

			sqlite3_reset(StmtInsGK);
			sqlite3_bind_blob(StmtInsGK, 1, Pso.GroupKey.GetData(), Pso.GroupKey.Num(), SQLITE_STATIC);
			sqlite3_bind_int (StmtInsGK, 2, (int32)Pso.GroupVersion);
			StepInsert(StmtInsGK);

			sqlite3_reset(StmtSelGK);
			sqlite3_bind_blob(StmtSelGK, 1, Pso.GroupKey.GetData(), Pso.GroupKey.Num(), SQLITE_STATIC);
			int64 GroupKeyId = 0;
			if (sqlite3_step(StmtSelGK) == SQLITE_ROW)
			{
				GroupKeyId = sqlite3_column_int64(StmtSelGK, 0);
			}

			for (const int64 ValKeyId : ValueKeyIds)
			{
				sqlite3_reset(StmtInsGrp);
				sqlite3_bind_int64(StmtInsGrp, 1, GroupKeyId);
				sqlite3_bind_int64(StmtInsGrp, 2, ValKeyId);
				StepInsert(StmtInsGrp);
			}
		}
	}

	sqlite3_finalize(StmtInsKey);
	sqlite3_finalize(StmtInsVal);
	sqlite3_finalize(StmtInsGK);
	sqlite3_finalize(StmtInsGrp);
	sqlite3_finalize(StmtSelKey);
	sqlite3_finalize(StmtSelGK);

	// COMMIT/ROLLBACK is best-effort, but a failed COMMIT means the inserts did not persist
	// despite bOk -- surface it and fail so the caller doesn't trust an empty/partial PSDB.
	if (!SqlExec(DB, bOk ? "COMMIT" : "ROLLBACK") && bOk)
	{
		UE_LOG(LogASDTool, Error, TEXT("WritePSDBEntries(Sql): COMMIT failed for %ls"), *Path);
		bOk = false;
	}

	const double Elapsed = FPlatformTime::Seconds() - T0;
	UE_LOG(LogASDTool, Display, TEXT("WritePSDBEntries(Sql): wrote %d PSO(s) in %.2fs to %ls"),
		Entries.Num(), Elapsed, *FPaths::GetCleanFilename(Path));
	return bOk;
}

static bool ReadPSDBMetadataRowsSql(sqlite3* DB, FPSDBMetadata& OutMeta)
{
	OutMeta = FPSDBMetadata{};

	bool bGotCompilerRow = false;
	bool bGotAppRow      = false;

	{
		sqlite3_stmt* Stmt = nullptr;
		if (SqlPrepare(DB, "SELECT abi, version, family FROM compiler_id WHERE id=0", &Stmt))
		{
			if (sqlite3_step(Stmt) == SQLITE_ROW)
			{
				bGotCompilerRow = true;
				OutMeta.Abi             = (uint64)sqlite3_column_int64(Stmt, 0);
				OutMeta.CompilerVersion = (uint64)sqlite3_column_int64(Stmt, 1);
				const unsigned char* Fam = sqlite3_column_text(Stmt, 2);
				if (Fam) { OutMeta.Family = UTF8_TO_TCHAR((const char*)Fam); }
			}
			sqlite3_finalize(Stmt);
		}
	}

	{
		sqlite3_stmt* Stmt = nullptr;
		if (SqlPrepare(DB,
			"SELECT exe_path, app_name, engine_name, app_version, engine_version, app_profile_version "
			"FROM app_id WHERE id=0",
			&Stmt))
		{
			if (sqlite3_step(Stmt) == SQLITE_ROW)
			{
				bGotAppRow = true;
				const unsigned char* Exe    = sqlite3_column_text(Stmt, 0);
				const unsigned char* App    = sqlite3_column_text(Stmt, 1);
				const unsigned char* Engine = sqlite3_column_text(Stmt, 2);
				if (Exe)    { OutMeta.ExePath    = UTF8_TO_TCHAR((const char*)Exe); }
				if (App)    { OutMeta.AppName    = UTF8_TO_TCHAR((const char*)App); }
				if (Engine) { OutMeta.EngineName = UTF8_TO_TCHAR((const char*)Engine); }
				OutMeta.AppVersion        = (uint64)sqlite3_column_int64(Stmt, 3);
				OutMeta.EngineVersion     = (uint64)sqlite3_column_int64(Stmt, 4);
				OutMeta.AppProfileVersion = (uint64)sqlite3_column_int64(Stmt, 5);
			}
			sqlite3_finalize(Stmt);
		}
	}

	// Both rows are required for a complete metadata read. Return the honest result; the
	// shard-read path treats job metadata as canonical regardless of this.
	return bGotCompilerRow && bGotAppRow;
}

static bool ReadPSDBEntriesSql(
	const FString&        Path,
	FPSDBMetadata&        OutMeta,
	TArray<FPSDBEntry>&   OutEntries)
{
	OutEntries.Reset();

	sqlite3* DB = nullptr;
	if (sqlite3_open_v2(TCHAR_TO_UTF8(*Path), &DB, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK || !DB)
	{
		UE_LOG(LogASDTool, Error, TEXT("ReadPSDBEntries(Sql): sqlite3_open_v2 (RO) failed: %ls"), *Path);
		if (DB) { sqlite3_close(DB); }
		return false;
	}
	ON_SCOPE_EXIT { sqlite3_close(DB); };

	if (!ReadPSDBMetadataRowsSql(DB, OutMeta))
	{
		// Non-fatal: entries are still read below. Shard merges treat job metadata as canonical,
		// but a missing compiler_id/app_id row is worth surfacing.
		UE_LOG(LogASDTool, Warning, TEXT("ReadPSDBEntries(Sql): incomplete metadata in %ls"), *Path);
	}

	const double T0 = FPlatformTime::Seconds();

	// Single JOIN, one row per (groupkey, value); consecutive same-groupkey rows assemble
	// into one FPSDBEntry. ~73 MB/s for compute on testbed (~5x faster than the API read).
	const char* SQL =
		"SELECT gk.keyid, gk.key, gk.version, k.key, v.type, v.value "
		"FROM groupkeys gk "
		"JOIN groups g ON g.groupkeyid = gk.keyid "
		"JOIN keys   k ON k.keyid       = g.valuekeyid "
		"JOIN vals   v ON v.keyid       = k.keyid "
		"ORDER BY gk.keyid";

	sqlite3_stmt* Stmt = nullptr;
	if (!SqlPrepare(DB, SQL, &Stmt))
	{
		return false;
	}

	int64 LastGroupKeyId = -1;
	FPSDBEntry* CurEntry = nullptr;

	while (sqlite3_step(Stmt) == SQLITE_ROW)
	{
		const int64 GroupKeyId = sqlite3_column_int64(Stmt, 0);
		if (GroupKeyId != LastGroupKeyId)
		{
			CurEntry = &OutEntries.AddDefaulted_GetRef();
			LastGroupKeyId = GroupKeyId;

			const void* GkBlob = sqlite3_column_blob (Stmt, 1);
			const int32 GkSize = sqlite3_column_bytes(Stmt, 1);
			CurEntry->GroupVersion = (uint32)sqlite3_column_int(Stmt, 2);
			if (GkBlob && GkSize > 0)
			{
				CurEntry->GroupKey.SetNumUninitialized(GkSize);
				FMemory::Memcpy(CurEntry->GroupKey.GetData(), GkBlob, GkSize);
			}
		}

		const void* VkBlob  = sqlite3_column_blob (Stmt, 3);
		const int32 VkSize  = sqlite3_column_bytes(Stmt, 3);
		const int32 Type    = sqlite3_column_int  (Stmt, 4);
		const void* ValBlob = sqlite3_column_blob (Stmt, 5);
		const int32 ValSize = sqlite3_column_bytes(Stmt, 5);

		TArray<uint8>& ValueKey = CurEntry->ValueKeys.AddDefaulted_GetRef();
		if (VkBlob && VkSize > 0)
		{
			ValueKey.SetNumUninitialized(VkSize);
			FMemory::Memcpy(ValueKey.GetData(), VkBlob, VkSize);
		}

		CurEntry->Types.Add((D3D12_COMPILER_VALUE_TYPE)Type);

		TArray<uint8>& Value = CurEntry->Values.AddDefaulted_GetRef();
		if (ValBlob && ValSize > 0)
		{
			Value.SetNumUninitialized(ValSize);
			FMemory::Memcpy(Value.GetData(), ValBlob, ValSize);
		}
	}

	sqlite3_finalize(Stmt);

	const double Elapsed = FPlatformTime::Seconds() - T0;
	UE_LOG(LogASDTool, Verbose, TEXT("ReadPSDBEntries(Sql): read %d PSO(s) in %.2fs from %ls"),
		OutEntries.Num(), Elapsed, *FPaths::GetCleanFilename(Path));
	return true;
}

//==================================================================================================
// D3D12 (IHV API) backend
//
// Streamlined into single function bodies -- no Open/SetMeta/Close lifecycle. Each call opens
// the compiler DLL, creates the factory, looks up the adapter family, creates the cache session,
// performs the operation, and tears everything down on the way out.
//
// Read is NOT supported (no group enumeration in the IHV API); returns false + logs.
//==================================================================================================

static bool WritePSDBEntriesD3D12(
	const FString&              Path,
	const FPSDBMetadata&        /*Meta*/,
	TConstArrayView<FPSDBEntry> Entries,
	const FPSDBD3D12Config&     Cfg)
{
	// Fresh file -- the IHV API creates the PSDB on first Store*. AppDesc validation only
	// fires when re-opening an existing file.
	if (FPaths::FileExists(Path))
	{
		IFileManager::Get().Delete(*Path);
	}
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), /*Tree=*/true);

	HMODULE Module = LoadLibrary(*Cfg.CompilerDllPath);
	if (!Module)
	{
		UE_LOG(LogASDTool, Error, TEXT("WritePSDBEntries(D3D12): LoadLibrary failed: %ls"), *Cfg.CompilerDllPath);
		return false;
	}
	ON_SCOPE_EXIT { FreeLibrary(Module); };

	auto* CreateFn = reinterpret_cast<PFN_D3D12_COMPILER_CREATE_FACTORY>(
		reinterpret_cast<void*>(GetProcAddress(Module, "D3D12CompilerCreateFactory")));
	if (!CreateFn)
	{
		UE_LOG(LogASDTool, Error, TEXT("WritePSDBEntries(D3D12): D3D12CompilerCreateFactory not exported"));
		return false;
	}

	ID3D12CompilerFactory* Factory = nullptr;
	HRESULT Hr = CreateFn(*Cfg.PluginDllPath, IID_PPV_ARGS(&Factory));
	if (FAILED(Hr) || !Factory)
	{
		UE_LOG(LogASDTool, Error, TEXT("WritePSDBEntries(D3D12): CreateFactory failed: 0x%08X"), Hr);
		return false;
	}
	ON_SCOPE_EXIT { Factory->Release(); };

	UINT FamilyIndex = UINT_MAX;
	for (UINT i = 0; ; ++i)
	{
		D3D12_ADAPTER_FAMILY F = {};
		if (FAILED(Factory->EnumerateAdapterFamilies(i, &F)))
		{
			break;
		}
		if (FString(F.szAdapterFamily) == Cfg.AdapterFamilyName)
		{
			FamilyIndex = i;
			break;
		}
	}
	if (FamilyIndex == UINT_MAX)
	{
		UE_LOG(LogASDTool, Error, TEXT("WritePSDBEntries(D3D12): adapter family '%ls' not found in plugin '%ls'"),
			*Cfg.AdapterFamilyName, *Cfg.PluginDllPath);
		return false;
	}

	D3D12_COMPILER_TARGET Target = {};
	Target.AdapterFamilyIndex = FamilyIndex;
	Target.ABIVersion         = Cfg.ABIVersion;

	D3D12_COMPILER_DATABASE_PATH DbPath = {};
	DbPath.Types = D3D12_COMPILER_VALUE_TYPE_FLAGS_OBJECT_CODE | D3D12_COMPILER_VALUE_TYPE_FLAGS_METADATA;
	DbPath.pPath = *Path;

	ID3D12CompilerCacheSession* Session = nullptr;
	Hr = Factory->CreateCompilerCacheSession(&DbPath, /*NumPaths=*/1, &Target, &Cfg.AppDesc, IID_PPV_ARGS(&Session));
	if (FAILED(Hr) || !Session)
	{
		UE_LOG(LogASDTool, Error, TEXT("WritePSDBEntries(D3D12): CreateCompilerCacheSession failed: 0x%08X (%ls)"),
			Hr, *Path);
		return false;
	}
	ON_SCOPE_EXIT { Session->Release(); };

	const double T0 = FPlatformTime::Seconds();

	bool bAllStored = true;

	for (const FPSDBEntry& Pso : Entries)
	{
		// Value keys go in verbatim -- the API does not rehash on Store (verified by
		// VerifyCacheAPI roundtrip).
		for (int32 v = 0; v < Pso.Values.Num() && v < Pso.ValueKeys.Num() && v < Pso.Types.Num(); ++v)
		{
			D3D12_COMPILER_CACHE_VALUE_KEY VK = {};
			VK.pKey    = Pso.ValueKeys[v].GetData();
			VK.KeySize = Pso.ValueKeys[v].Num();

			D3D12_COMPILER_CACHE_TYPED_CONST_VALUE Typed = {};
			Typed.Type            = Pso.Types[v];
			Typed.Value.pValue    = Pso.Values[v].GetData();
			Typed.Value.ValueSize = Pso.Values[v].Num();

			Hr = Session->StoreValue(&VK, &Typed, /*NumTypedValues=*/1);
			if (FAILED(Hr))
			{
				UE_LOG(LogASDTool, Warning, TEXT("WritePSDBEntries(D3D12): StoreValue failed: 0x%08X"), Hr);
				bAllStored = false;
			}
		}

		TArray<D3D12_COMPILER_CACHE_VALUE_KEY, TInlineAllocator<4>> VKArr;
		VKArr.Reserve(Pso.ValueKeys.Num());
		for (const TArray<uint8>& Bytes : Pso.ValueKeys)
		{
			D3D12_COMPILER_CACHE_VALUE_KEY VK = {};
			VK.pKey    = Bytes.GetData();
			VK.KeySize = Bytes.Num();
			VKArr.Add(VK);
		}

		D3D12_COMPILER_CACHE_GROUP_KEY GK = {};
		GK.pKey    = Pso.GroupKey.GetData();
		GK.KeySize = Pso.GroupKey.Num();

		Hr = Session->StoreGroupValueKeys(&GK, Pso.GroupVersion, VKArr.GetData(), VKArr.Num());
		if (FAILED(Hr))
		{
			UE_LOG(LogASDTool, Warning, TEXT("WritePSDBEntries(D3D12): StoreGroupValueKeys failed: 0x%08X"), Hr);
			bAllStored = false;
		}
	}

	const double Elapsed = FPlatformTime::Seconds() - T0;
	UE_LOG(LogASDTool, Display, TEXT("WritePSDBEntries(D3D12): wrote %d PSO(s) in %.2fs to %ls"),
		Entries.Num(), Elapsed, *FPaths::GetCleanFilename(Path));
	return bAllStored;
}

//==================================================================================================
// Public dispatchers
//==================================================================================================

bool WritePSDBEntries(
	const FString&                Path,
	EPSDBBackend                  Backend,
	const FPSDBMetadata&          Meta,
	TConstArrayView<FPSDBEntry>   Entries,
	const FPSDBD3D12Config*       D3D12Config)
{
	switch (Backend)
	{
	case EPSDBBackend::Sql:
		return WritePSDBEntriesSql(Path, Meta, Entries);

	case EPSDBBackend::D3D12:
		if (!D3D12Config)
		{
			UE_LOG(LogASDTool, Error, TEXT("WritePSDBEntries: Backend=D3D12 requires a non-null FPSDBD3D12Config."));
			return false;
		}
		return WritePSDBEntriesD3D12(Path, Meta, Entries, *D3D12Config);
	}

	checkNoEntry();
	return false;
}

bool ReadPSDBEntries(
	const FString&        Path,
	EPSDBBackend          Backend,
	FPSDBMetadata&        OutMeta,
	TArray<FPSDBEntry>&   OutEntries)
{
	switch (Backend)
	{
	case EPSDBBackend::Sql:
		return ReadPSDBEntriesSql(Path, OutMeta, OutEntries);

	case EPSDBBackend::D3D12:
		// IHV API has no group enumeration. Callers that need to read PSDB contents must pass
		// Backend=Sql.
		UE_LOG(LogASDTool, Warning,
			TEXT("ReadPSDBEntries: Backend=D3D12 is not supported (IHV API has no group enumeration). "
			     "Pass Backend=Sql for read operations. (%ls)"),
			*Path);
		return false;
	}

	checkNoEntry();
	return false;
}

} // namespace ASDTool
