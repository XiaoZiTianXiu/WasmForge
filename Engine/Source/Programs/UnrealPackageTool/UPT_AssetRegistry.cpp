// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealPackageTool.h"

#include "AssetRegistry/AssetRegistryState.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Logging/StructuredLog.h"
#include "Misc/ScopeExit.h"
#include "Serialization/StructuredArchiveFormatter.h"
#include "Serialization/Formatters/JsonArchiveOutputFormatter.h"
#include "SQLiteDatabase.h"
#include "SQLiteTypes.h"

// Undefine legacy macro that conflicts with function names in CLI11
#undef check

THIRD_PARTY_INCLUDES_START
#include "CLI/CLI.hpp"
THIRD_PARTY_INCLUDES_END

namespace UE::PackageTool
{

enum class EOutputType
{
	Stdout,
	File,
	Directory
};

class FSubcommand_AssetRegistry : public FSubcommand
{
	FSharedParameters* Shared = nullptr;

	// Path to input asset registry state as a .bin file
	// Some subcommands alllow multiple inputs 
	TArray<FString> BinInput;

	// Path to .ucookmeta input file
	// Some subcommands alllow multiple inputs 
	// TODO: Determine if this is useful for SQLite mode
	// TArray<FString> CookMetaInput;

	EOutputType OutputType = EOutputType::Stdout;
	// Path to output file or directory
	FString OutputPath;

	bool bDump = false;

	struct FPrintOptions
	{
		bool bAssetNames = false;
		bool bTags = false;
	} PrintOptions;;

	struct FSQLiteOptions
	{
		bool bUpdate = false;
	} SQLiteOptions;

	struct FDumpOptions
	{
		bool bAll = false;
		bool bByObjectPath = false;
		bool bByPackageName = false;
		bool bByPath = false;
		bool bByClass = false;
		bool bByTag = false;
		bool bAssetTags = false;
		bool bDependencies = false;
		bool bDependencyDetails = false;
		bool bLegacyDependencies = false;
		bool bPackageData = false;
		bool bAssetBundles = false;
	} DumpOptions;

	virtual void RegisterSubcommand(FSharedParameters* InShared, CLI::App* App) override;
	void Main_Print();
	void Main_SQLite();
#if ASSET_REGISTRY_STATE_DUMPING_ENABLED
	void Main_Dump();
#endif // ASSET_REGISTRY_STATE_DUMPING_ENABLED

	// Main_SQLite pieces
	void ApplyDatabasePragmas(FSQLiteDatabase& DB);
	void EnsureSchema(FSQLiteDatabase& DB);
	void ImportAssetRegistryBin(FSQLiteDatabase& DB, const FString& BinInputPath);

	// SQLite helpers
	FSQLitePreparedStatement PrepareStatement(FSQLiteDatabase& DB, const TCHAR* Statement);
	
	// Execute a prepared statement and fetch no results
	template<typename... ParameterTypes>
	void Execute0(FSQLitePreparedStatement& Statement, ParameterTypes&&... ParameterValues);
	// Execute a prepared statement and fetch a single result
	template<typename ReturnType, typename... ParameterTypes>
	ReturnType Execute1(FSQLitePreparedStatement& Statement, ParameterTypes&&... ParameterValues);

	// Helper to create output files. Filename will be used when the output type is directory
	FOutput CreateOutput(FStringView Filename);
	FStructuredOutput CreateStructuredOutput(FStringView Filename);
	
	static FAssetRegistryState LoadAssetRegistryState(const TCHAR* Path);
};

void FSubcommand_AssetRegistry::RegisterSubcommand(FSharedParameters* InShared, CLI::App* App)
{
	Shared = InShared;
	CLI::App* Sub = App->add_subcommand("AssetRegistry", "Read asset registry bin/cache files and modify or output that data");

	auto AddInputGroup = [this](CLI::App* To)
	{
		CLI::Option_group* InputGroup = To->add_option_group("Input", "Where to get asset registry data data from");
		InputGroup->require_option(1, 1);
		InputGroup->add_option("--bin",
			"Path to a .bin file containing a saved asset registry, e.g. the output DevelopmentAssetRegistry.bin file from the cooker")
			->each([this](const std::string& s) 
			{
				BinInput.Reset();
				BinInput.Emplace(ConvertPathParameter(s));
			});
	};

	auto AddOutputGroup = [this](CLI::App* To)
	{ 
		CLI::Option_group* OutputGroup = To->add_option_group("Output", "Where to write output data to");
		// CLI::Option_group* OutputGroup = Sub->add_option_group("Output",);
		OutputGroup->require_option(1, 1);
		OutputGroup->add_option("--out-file,-o", "Write all output to the destination file")
			->each([this](const std::string& s) 
			{
				OutputType = EOutputType::File;
				OutputPath = ConvertPathParameter(s); 
			});
		OutputGroup->add_option("--out-dir", "Write all output to files in the destination directory")
			->each([this](const std::string& s) 
			{
				OutputType = EOutputType::Directory;
				OutputPath = ConvertPathParameter(s); 
			});
	};

	CLI::App* Sub_Print = Sub->add_subcommand("Print", "Print out some data from the asset registry")
		->final_callback([this]() { Main_Print(); });
	Sub_Print->add_flag("--asset-names", PrintOptions.bAssetNames, "Print all asset names");
	Sub_Print->add_flag("--tags", PrintOptions.bTags, "Print all known asset registry tags");
	Sub_Print->require_option();
	AddInputGroup(Sub_Print);
	AddOutputGroup(Sub_Print);

	{ 
		CLI::App* Sub_SQLite = Sub->add_subcommand("SQLite", "Create or update an sqlite database with asset registry data")
			->final_callback([this]() { Main_SQLite(); })
			->footer("Note that this is an experimental feature and the table structure of the database is subject to change.");

		CLI::Option_group* InputGroup = Sub_SQLite->add_option_group("Input", "Where to get asset registry data data from");
		InputGroup->require_option();
		InputGroup->add_option("--bin,-b",
			"Path to a .bin file containing a saved asset registry, e.g. the output DevelopmentAssetRegistry.bin file from the cooker")
			->multi_option_policy(CLI::MultiOptionPolicy::TakeAll)
			->each([this](const std::string& s) { BinInput.Emplace(ConvertPathParameter(s)); });
		// InputGroup->add_option("--cookmeta,-c", "Path to a .ucookmeta file containing additional information about assets (e.g. compressed sizes)")
		// 	->each([this](const std::string& s) 
		// 	{
		// 		CookMetaInput.Emplace(ConvertPathParameter(s)); 
		// 	});
		
		Sub_SQLite->add_option("--out-file,-o", "Output file for the database")
			->required()
			->each([this](const std::string& s) 
			{
				OutputType = EOutputType::File;
				OutputPath = ConvertPathParameter(s); 
			});
		Sub_SQLite->add_flag("--update,-u", SQLiteOptions.bUpdate, "Update the database rather than overwriting it");
	}

#if ASSET_REGISTRY_STATE_DUMPING_ENABLED
	CLI::App* Sub_Dump = Sub->add_subcommand("Dump", "Dump the complete asset registry")
		->final_callback([this]() { Main_Dump(); });
	AddInputGroup(Sub_Dump);
	AddOutputGroup(Sub_Dump);

	Sub_Dump->add_flag("--all", DumpOptions.bAll,"Output all information in the asset registry");
	Sub_Dump->add_flag("--by-object-path", DumpOptions.bByObjectPath,"Output the path of each asset in the asset registry");
	Sub_Dump->add_flag("--by-package-name", DumpOptions.bByPackageName, "Output each asset in the asset registry grouped by package name");
	Sub_Dump->add_flag("--by-path", DumpOptions.bByPath, "Output each asset in the asset registry grouped by package path (package name without everything past the last /)");
	Sub_Dump->add_flag("--by-class", DumpOptions.bByClass,"Output each asset in the asset registry grouped by class");
	Sub_Dump->add_flag("--by-tag", DumpOptions.bByTag,"Output each asset in the asset registry grouped by asset tag (i.e. assets may appear more than once)");
	Sub_Dump->add_flag("--asset-tags", DumpOptions.bAssetTags,"Output each asset in the asset registry and the tags it has");
	Sub_Dump->add_flag("--dependencies", DumpOptions.bDependencies, "Output each dependency node in the asset registry without listing all dependencies from it");
	Sub_Dump->add_flag("--dependency-details", DumpOptions.bDependencyDetails,"Output each dependency node in the asset registry and list all basic dependencies from it");
	Sub_Dump->add_flag("--legacy-dependencies", DumpOptions.bLegacyDependencies, "Output each dependency node in the asset registry and list all detailed dependencies from it");
	Sub_Dump->add_flag("--package-data", DumpOptions.bPackageData,"Output information about each package file in the asset registry");
	Sub_Dump->add_flag("--asset-bundles", DumpOptions.bAssetBundles,"Output the contents of each asset bundle in the asset registry");
#endif // ASSET_REGISTRY_STATE_DUMPING_ENABLED
}

FOutput FSubcommand_AssetRegistry::CreateOutput(FStringView Filename)
{
	IFileManager& FM = IFileManager::Get();
	TUniquePtr<FArchive> Output;
	switch (OutputType)
	{
	case EOutputType::Stdout:
		Output.Reset(new FArchiveStdOut);
		break;
	case EOutputType::File:
		{
			Output.Reset(FM.CreateFileWriter(*OutputPath));
		}
		break;
	case EOutputType::Directory:
		{
			if (!FM.DirectoryExists(*OutputPath))
			{
				if (!FM.MakeDirectory(*OutputPath, true))
				{
					throw CLI::Error("FailedToCreateOutDirectory", "Failed to create output directory", 1);
				}
			}

			TStringBuilder<512> FilePath;
			FPathViews::Append(FilePath, OutputPath, Filename);
			Output.Reset(FM.CreateFileWriter(*FilePath));
		}
		break;
	}

	if (!Output.Get())
	{
		throw CLI::Error("FailedToOpenOutFile", "Failed to open output file", 1);
	}

	return FOutput{ MoveTemp(Output) };
}

FStructuredOutput FSubcommand_AssetRegistry::CreateStructuredOutput(FStringView Filename)
{
	return FStructuredOutput{CreateOutput(Filename)};
}

FAssetRegistryState FSubcommand_AssetRegistry::LoadAssetRegistryState(const TCHAR* Path)
{
	FAssetRegistryState State;
	FAssetRegistryLoadOptions LoadOptions;
	LoadOptions.ParallelWorkers = FPlatformMisc::NumberOfCoresIncludingHyperthreads();
	FAssetRegistryVersion::Type Version = FAssetRegistryVersion::PreVersioning;
	if (Path && *Path != '\0')
	{
		if (!FAssetRegistryState::LoadFromDisk(Path, LoadOptions, State, &Version))
		{
			throw CLI::Error("FailedToLoadAssetRegistry", "Failed to load asset registry state", 1);
		}
	}

	return MoveTemp(State);
}

FSQLitePreparedStatement FSubcommand_AssetRegistry::PrepareStatement(FSQLiteDatabase& DB, const TCHAR* Statement)
{
	FSQLitePreparedStatement Prepared;
	if (!Prepared.Create(DB, Statement))
	{
		throw CLI::Error("FailedToCreatePreparedStatement", "Failed to create prepared statement", 1);
	}
	return Prepared;
}

template<typename... ParameterTypes>
void FSubcommand_AssetRegistry::Execute0(FSQLitePreparedStatement& Statement, ParameterTypes&&... ParameterValues)
{
	Statement.Reset();
	Statement.ClearBindings();

	int32 i = 1;
	VisitTupleElements([&](auto&& Param)
	{
		Statement.SetBindingValueByIndex(i++, Forward<decltype(Param)>(Param));
	}, MakeTuple(Forward<ParameterTypes>(ParameterValues)...));

	const bool bSuccess = Statement.Execute();
	if (!bSuccess)
	{
		throw CLI::Error("FailedToExecuteStatement", "Failed to execute prepared statement", 1);
	}
}
template<typename ReturnType, typename... ParameterTypes>
ReturnType FSubcommand_AssetRegistry::Execute1(FSQLitePreparedStatement& Statement, ParameterTypes&&... ParameterValues)
{
	Statement.Reset();
	Statement.ClearBindings();

	int32 i = 1;
	VisitTupleElements([&](auto&& Param)
	{
		Statement.SetBindingValueByIndex(i++, Forward<decltype(Param)>(Param));
	}, MakeTuple(Forward<ParameterTypes>(ParameterValues)...));

	ReturnType ReturnValue = {};
	bool bExecuted = false;
	const bool bSuccess = 0 != Statement.Execute([&](const FSQLitePreparedStatement& Stmt)
	{
		bExecuted = true;
		Stmt.GetColumnValueByIndex(0, ReturnValue);
		return ESQLitePreparedStatementExecuteRowResult::Stop;
	});
	if (!bSuccess)
	{
		throw CLI::Error("FailedToExecuteStatement", "Failed to execute prepared statement", 1);
	}
	checkf(bExecuted, TEXT("Expected a result from SQLite statement"));
	return ReturnValue;
}

void FSubcommand_AssetRegistry::Main_SQLite()
{
	// Re-enable some logging since we aren't using stdout
	FSelfRegisteringExec::StaticExec(nullptr, TEXT("log reset"), *GLog);

	IFileManager& FM = IFileManager::Get();
	if (!SQLiteOptions.bUpdate && FM.FileExists(*OutputPath))
	{
		FM.Delete(*OutputPath);
	}

	FSQLiteDatabase DB;
	DB.Open(*OutputPath);

	if (!DB.IsValid())
	{
		throw CLI::Error("FailedToOpenDB", "Failed to open database");
	}

	ON_SCOPE_EXIT
	{
		DB.Close();
	};

	ApplyDatabasePragmas(DB);
	EnsureSchema(DB);

	for (const FString& BinInputPath : BinInput)
	{
		ImportAssetRegistryBin(DB, BinInputPath);
	}
}

void FSubcommand_AssetRegistry::ApplyDatabasePragmas(FSQLiteDatabase& DB)
{
	int64 CacheSize = 0;
	{ 
		FSQLitePreparedStatement Cache = DB.PrepareStatement(TEXT("PRAGMA page_size;"));
		Cache.Step();
		Cache.GetColumnValueByIndex(0, CacheSize);
	}
	UE_LOGFMT(LogUnrealPackageTool, Display, "Existing page size: {Result}", CacheSize);
	if (CacheSize != 65536) 
	{
		DB.Execute(TEXT("PRAGMA page_size=65536; VACUUM;"));
		FSQLitePreparedStatement Cache = DB.PrepareStatement(TEXT("PRAGMA page_size;"));
		Cache.Step();
		Cache.GetColumnValueByIndex(0, CacheSize);
		UE_LOGFMT(LogUnrealPackageTool, Display, "New page size: {Result}", CacheSize);
	}

	// don't bother waiting for disk to flush (let the OS handle it)
	DB.Execute(TEXT("PRAGMA synchronous=OFF;"));
	// 1000 page cache
	DB.Execute(TEXT("PRAGMA cache_size=1000;"));
	// hold the file lock the whole time.
	DB.Execute(TEXT("PRAGMA locking_mode=EXCLUSIVE;"));
	// Temporary tables are in memory only
	DB.Execute(TEXT("PRAGMA temp_store=MEMORY;"));
	// WAL is faster in most scenarios according to documentation
	DB.Execute(TEXT("PRAGMA journal_mode=WAL;"));
}

void FSubcommand_AssetRegistry::EnsureSchema(FSQLiteDatabase& DB)
{
	// Each upsert below targets one of these UNIQUE constraints. Re-imports against a database
	// produced by an older build of this tool may need to be rebuilt from scratch.

	DB.Execute(
		TEXT("CREATE TABLE IF NOT EXISTS AssetClasses (")
			TEXT("PackageName TEXT COLLATE NOCASE, ")
			TEXT("ClassName TEXT COLLATE NOCASE, ")
			TEXT("UNIQUE (PackageName, ClassName)")
		TEXT(");")
	);

	DB.Execute(
		TEXT("CREATE TABLE IF NOT EXISTS Packages (")
			TEXT("PackageName TEXT COLLATE NOCASE, ")
			TEXT("UNIQUE (PackageName)")
		TEXT(");")
	);

	DB.Execute(
		TEXT("CREATE TABLE IF NOT EXISTS PackageDependencies_Game (")
			TEXT("FromPackageId INTEGER, ")
			TEXT("ToPackageId INTEGER, ")
			TEXT("UNIQUE (FromPackageId, ToPackageId), ")
			TEXT("FOREIGN KEY (FromPackageId) REFERENCES Packages(ROWID), ")
			TEXT("FOREIGN KEY (ToPackageId) REFERENCES Packages(ROWID)")
		TEXT(");")
	);
	DB.Execute(
		TEXT("CREATE TABLE IF NOT EXISTS PackageDependencies_Build (")
			TEXT("FromPackageId INTEGER, ")
			TEXT("ToPackageId INTEGER, ")
			TEXT("UNIQUE (FromPackageId, ToPackageId), ")
			TEXT("FOREIGN KEY (FromPackageId) REFERENCES Packages(ROWID), ")
			TEXT("FOREIGN KEY (ToPackageId) REFERENCES Packages(ROWID)")
		TEXT(");")
	);
	DB.Execute(
		TEXT("CREATE TABLE IF NOT EXISTS PackageDependencies_Hard (")
			TEXT("FromPackageId INTEGER, ")
			TEXT("ToPackageId INTEGER, ")
			TEXT("UNIQUE (FromPackageId, ToPackageId), ")
			TEXT("FOREIGN KEY (FromPackageId) REFERENCES Packages(ROWID), ")
			TEXT("FOREIGN KEY (ToPackageId) REFERENCES Packages(ROWID)")
		TEXT(");")
	);

	DB.Execute(
		TEXT("CREATE TABLE IF NOT EXISTS Assets (")
			TEXT("PackageId INTEGER, ")
			TEXT("AssetName TEXT COLLATE NOCASE, ")
			TEXT("AssetClassId INTEGER, ")
			TEXT("OptionalOuterPath TEXT COLLATE NOCASE, ")
			TEXT("PackageFlags INTEGER, ") // TODO: Move to a separate table?
			TEXT("UNIQUE (PackageId, AssetName), ")
			TEXT("FOREIGN KEY (PackageId) REFERENCES Packages(ROWID), ")
			TEXT("FOREIGN KEY (AssetClassId) REFERENCES AssetClasses(ROWID)")
		TEXT(");")
	);

	DB.Execute(
		TEXT("CREATE TABLE IF NOT EXISTS Tags (")
			TEXT("TagName TEXT COLLATE NOCASE, ")
			TEXT("UNIQUE (TagName)")
		TEXT(");")
	);

	DB.Execute(
		TEXT("CREATE TABLE IF NOT EXISTS AssetTags (")
			TEXT("AssetId INTEGER, ")
			TEXT("TagId INTEGER, ")
			TEXT("TagValue TEXT COLLATE NOCASE, ")
			TEXT("UNIQUE (AssetId, TagId), ")
			TEXT("FOREIGN KEY (AssetId) REFERENCES Assets(ROWID), ")
			TEXT("FOREIGN KEY (TagId) REFERENCES Tags(ROWID)")
		TEXT(");")
	);
}

void FSubcommand_AssetRegistry::ImportAssetRegistryBin(FSQLiteDatabase& DB, const FString& BinInputPath)
{
	double StartTime = FPlatformTime::Seconds();
	UE_LOGFMT(LogUnrealPackageTool, Display, "Trying to load asset registry state from {Path}", BinInputPath);
	FAssetRegistryState State = LoadAssetRegistryState(*BinInputPath);
	UE_LOGFMT(LogUnrealPackageTool, Display, "Loaded in {Duration}s", FPlatformTime::Seconds() - StartTime);
	StartTime = FPlatformTime::Seconds();

	DB.Execute(TEXT("BEGIN IMMEDIATE TRANSACTION;"));
	bool bCommitted = false;

	ON_SCOPE_EXIT
	{
		if (!bCommitted)
		{
			DB.Execute(TEXT("ROLLBACK;"));
		}
	};

	// ON CONFLICT DO UPDATE SET X=Excluded.X is a no-op write whose only purpose is to make
	// RETURNING fire on the conflict branch. Plain INSERT OR IGNORE ... RETURNING doesn't
	// return the existing rowid, which would force a follow-up SELECT.
	FSQLitePreparedStatement InsertPackage = PrepareStatement(DB,
		TEXT("INSERT INTO Packages (PackageName) VALUES (?1) ")
		TEXT("ON CONFLICT DO UPDATE SET PackageName=Excluded.PackageName RETURNING ROWID;"));
	FSQLitePreparedStatement InsertClass = PrepareStatement(DB,
		TEXT("INSERT INTO AssetClasses (PackageName, ClassName) VALUES (?1, ?2) ")
		TEXT("ON CONFLICT DO UPDATE SET PackageName=Excluded.PackageName RETURNING ROWID;"));
	FSQLitePreparedStatement InsertTag = PrepareStatement(DB,
		TEXT("INSERT INTO Tags (TagName) VALUES (?1) ")
		TEXT("ON CONFLICT DO UPDATE SET TagName=Excluded.TagName RETURNING ROWID;"));
	// Asset upsert: the new bin is authoritative for any (package, name) it touches, so the
	// non-key columns get overwritten on conflict.
	FSQLitePreparedStatement InsertAsset = PrepareStatement(DB,
		TEXT("INSERT INTO Assets (PackageId, AssetName, AssetClassId, OptionalOuterPath, PackageFlags) ")
		TEXT("VALUES (?1, ?2, ?3, ?4, ?5) ")
		TEXT("ON CONFLICT (PackageId, AssetName) DO UPDATE SET ")
			TEXT("AssetClassId=Excluded.AssetClassId, ")
			TEXT("OptionalOuterPath=Excluded.OptionalOuterPath, ")
			TEXT("PackageFlags=Excluded.PackageFlags ")
		TEXT("RETURNING ROWID;"));
	FSQLitePreparedStatement DeleteAssetTags = PrepareStatement(DB,
		TEXT("DELETE FROM AssetTags WHERE AssetId=?1;"));
	FSQLitePreparedStatement InsertAssetTag = PrepareStatement(DB,
		TEXT("INSERT INTO AssetTags (AssetId, TagId, TagValue) VALUES (?1, ?2, ?3);"));
	FSQLitePreparedStatement DeleteGameDependencies = PrepareStatement(DB,
		TEXT("DELETE FROM PackageDependencies_Game WHERE FromPackageId=?1; "));
	FSQLitePreparedStatement InsertGameDependency = PrepareStatement(DB,
		TEXT("INSERT INTO PackageDependencies_Game (FromPackageId, ToPackageId) VALUES (?1, ?2) ")
		TEXT("ON CONFLICT DO NOTHING;"));
	FSQLitePreparedStatement DeleteBuildDependencies = PrepareStatement(DB,
		TEXT("DELETE FROM PackageDependencies_Build WHERE FromPackageId=?1; "));
	FSQLitePreparedStatement InsertBuildDependency = PrepareStatement(DB,
		TEXT("INSERT INTO PackageDependencies_Build (FromPackageId, ToPackageId) VALUES (?1, ?2) ")
		TEXT("ON CONFLICT DO NOTHING;"));
	FSQLitePreparedStatement DeleteHardDependencies = PrepareStatement(DB,
		TEXT("DELETE FROM PackageDependencies_Hard WHERE FromPackageId=?1; "));
	FSQLitePreparedStatement InsertHardDependency = PrepareStatement(DB,
		TEXT("INSERT INTO PackageDependencies_Hard (FromPackageId, ToPackageId) VALUES (?1, ?2) ")
		TEXT("ON CONFLICT DO NOTHING;"));

	// TODO: FPackageData, keeping package id stable and/or removing other tables that use it
	TMap<FName, int64> PackageRowIds;
	TMap<FTopLevelAssetPath, int64> AssetClassRowIds;
	TMap<FName, int64> TagRowIds;

	auto GetPackageRowId = [&](FName PackageName) -> int64
	{
		if (const int64* Existing = PackageRowIds.Find(PackageName))
		{
			return *Existing;
		}
		const int64 RowId = Execute1<int64>(InsertPackage, PackageName);
		PackageRowIds.Add(PackageName, RowId);
		return RowId;
	};
	auto GetAssetClassRowId = [&](const FTopLevelAssetPath& ClassPath) -> int64
	{
		if (const int64* Existing = AssetClassRowIds.Find(ClassPath))
		{
			return *Existing;
		}
		const int64 RowId = Execute1<int64>(InsertClass, ClassPath.GetPackageName(), ClassPath.GetAssetName());
		AssetClassRowIds.Add(ClassPath, RowId);
		return RowId;
	};
	auto GetTagRowId = [&](FName TagName) -> int64
	{
		if (const int64* Existing = TagRowIds.Find(TagName))
		{
			return *Existing;
		}
		const int64 RowId = Execute1<int64>(InsertTag, TagName);
		TagRowIds.Add(TagName, RowId);
		return RowId;
	};

	int32 NumAssets = 0;
	int32 NumTagValues = 0;
	State.EnumerateAllAssets([&](const FAssetData& AssetData)
	{
		const int64 PackageRowId = GetPackageRowId(AssetData.PackageName);
		const int64 AssetClassRowId = GetAssetClassRowId(AssetData.AssetClassPath);

		const int64 AssetRowId = Execute1<int64>(InsertAsset,
			PackageRowId,
			AssetData.AssetName,
			AssetClassRowId,
			AssetData.GetOptionalOuterPathName(),
			AssetData.PackageFlags);

		// The new bin owns its assets' tag sets; wipe any prior tag rows before inserting fresh ones.
		Execute0(DeleteAssetTags, AssetRowId);
		// Likewise for dependencies, but only deleting the FROM dependencies for this asset - may leave us out of sync but not handling that for now
		Execute0(DeleteGameDependencies, AssetRowId);
		Execute0(DeleteBuildDependencies, AssetRowId);
		Execute0(DeleteHardDependencies, AssetRowId);
		for (const TPair<FName, FAssetTagValueRef>& Tag : AssetData.TagsAndValues)
		{
			const int64 TagRowId = GetTagRowId(Tag.Key);
			Execute0(InsertAssetTag, AssetRowId, TagRowId, Tag.Value.AsString());
			++NumTagValues;
		}
		++NumAssets;
		return true;
	});
	UE_LOGFMT(LogUnrealPackageTool, Display,
		"Imported {AssetCount} assets, {TagValueCount} tag values, {ClassCount} classes, {TagNameCount} tag names, {PackageCount} packages in {Duration}s",
		NumAssets, NumTagValues, AssetClassRowIds.Num(), TagRowIds.Num(), PackageRowIds.Num(),
		FPlatformTime::Seconds() - StartTime);
	StartTime = FPlatformTime::Seconds();

	// Handle dependencies separately after all packages are added so we don't need to upsert packages during the loop
	int32 NumDependencyEdges = 0;
	TArray<FAssetDependency> OutDependencies;
	for (const TPair<FName, int64>& Pair : PackageRowIds)
	{
		OutDependencies.Reset();
		State.GetDependencies(FAssetIdentifier(Pair.Key), OutDependencies, UE::AssetRegistry::EDependencyCategory::Package);
		for (const FAssetDependency& Dependency : OutDependencies)
		{
			const int64* DependencyRowId = PackageRowIds.Find(Dependency.AssetId.PackageName);
			if (!DependencyRowId)
			{
				// This should only be the case for packages which are never part of the asset registry, such as /Script/ModuleName or /Engine/Transient.
				// We do not expect to drop real package dependencies here because every .bin should be internally consistent, 
				// i.e. covering an overlapping set of assets but including all necessary info for those objects
				// So EnumerateAllAssets above should have inserted all package that matter. 
				// If this changes, the fix would be to enforce an import ordering for "dependent" asset registry shards, i.e. match runtime chunk dependency order.
				continue;
			}
			if (EnumHasAllFlags(Dependency.Properties, UE::AssetRegistry::EDependencyProperty::Game))
			{
				Execute0(InsertGameDependency, Pair.Value, *DependencyRowId);
			}
			if (EnumHasAllFlags(Dependency.Properties, UE::AssetRegistry::EDependencyProperty::Build))
			{
				Execute0(InsertBuildDependency, Pair.Value, *DependencyRowId);
			}
			if (EnumHasAllFlags(Dependency.Properties, UE::AssetRegistry::EDependencyProperty::Hard))
			{
				Execute0(InsertHardDependency, Pair.Value, *DependencyRowId);
			}
			++NumDependencyEdges;
		}
	}
	UE_LOGFMT(LogUnrealPackageTool, Display, "Imported {Count} package dependency edges in {Duration}s", NumDependencyEdges, FPlatformTime::Seconds() - StartTime);

	// TODO: Non-package (searchable name) dependencies
	// TODO: Other types of dependency, can we query which asset identifiers exist without knowing?

	bCommitted = true;
	DB.Execute(TEXT("END TRANSACTION;"));
}

void FSubcommand_AssetRegistry::Main_Print()
{
	FAssetRegistryState State = LoadAssetRegistryState(BinInput.Num() ? *BinInput[0] : nullptr);

	FStructuredOutput Output = CreateStructuredOutput(TEXTVIEW("AssetRegistryData.txt"));
	FStructuredArchive::FRecord Root = Output->Open().EnterRecord();
	if (PrintOptions.bAssetNames)
	{
		FStructuredArchive::FStream Array = Root.EnterField(TEXT("AssetNames")).EnterStream();
		State.EnumerateAllAssets([&](const FAssetData& AssetData) 
		{
			FSoftObjectPath Path = AssetData.GetSoftObjectPath();
			Array << Path;
			return true;
		});
	}
	if (PrintOptions.bTags)
	{
		FStructuredArchive::FStream Array = Root.EnterField(TEXT("Tags")).EnterStream();
		State.EnumerateTags([&](FName TagName) 
		{
			Array << TagName;
			return true;
		});
	}

}

#if ASSET_REGISTRY_STATE_DUMPING_ENABLED
void FSubcommand_AssetRegistry::Main_Dump()
{
	FAssetRegistryState State = LoadAssetRegistryState(BinInput.Num() ? *BinInput[0] : nullptr);

	TArray<FString> Pages;
	
	// TODO: Move args directly to option parsing
	TArray<FString> Args;
	if (DumpOptions.bAll)
	{
		Args.Emplace(TEXT("All"));
	}

	if (DumpOptions.bByObjectPath)
	{
		Args.Emplace(TEXT("ObjectPath"));
	}

	if (DumpOptions.bByPackageName)
	{
		Args.Emplace(TEXT("PackageName"));
	}

	if (DumpOptions.bByPath)
	{
		Args.Emplace(TEXT("Path"));
	}

	if (DumpOptions.bByClass)
	{
		Args.Emplace(TEXT("Class"));
	}

	if (DumpOptions.bByTag)
	{
		Args.Emplace(TEXT("Tag"));
	}

	if (DumpOptions.bAssetTags)
	{
		Args.Emplace(TEXT("AssetTags"));
	}

	if (DumpOptions.bDependencies)
	{
		Args.Emplace(TEXT("Dependencies"));
	}

	if (DumpOptions.bDependencyDetails)
	{
		Args.Emplace(TEXT("DependencyDetails"));
	}

	if (DumpOptions.bLegacyDependencies)
	{
		Args.Emplace(TEXT("LegacyDependencies"));
	}

	if (DumpOptions.bPackageData)
	{
		Args.Emplace(TEXT("PackageData"));
	}

	if (DumpOptions.bAssetBundles)
	{
		Args.Emplace(TEXT("AssetBundles"));
	}

	State.Dump(Args, Pages, 10000);
	for (int32 i=0; i < Pages.Num(); ++i)
	{
		FOutput Output = CreateOutput(WriteToString<256>(TEXT("AssetRegistryDump_"), i, TEXT(".txt")));
		WriteString(Pages[i], *Output.Archive);
	}
}
#endif // ASSET_REGISTRY_STATE_DUMPING_ENABLED

FSubcommand_AssetRegistry GSubcommand_AssetRegistry;

}