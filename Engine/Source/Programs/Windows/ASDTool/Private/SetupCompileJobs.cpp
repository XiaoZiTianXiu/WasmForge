// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ASDToolCommands.h"

#include "ASDCompileJobList.h"
#include "ASDCompileProfile.h"
#include "ASDCompression.h"
#include "ASDToolUtil.h"
#include "ASDUtils.h"
#include "CompileDiscovery.h"
#include "Containers/Set.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace ASDTool
{

//--------------------------------------------------------------------------------------------------
// Command-line arguments for setupcompilejobs.
//--------------------------------------------------------------------------------------------------

struct FSetupArgs
{
	FString SODBPath;               // -SODBPath=<file_or_dir>
	FString OutputDir;              // -OutputDir=<dir>   (used to form per-job OutputPath and as the default JobListFile location)
	FString PluginDir;              // -PluginDir=<dir>   (required; IHV plugin DLL root)
	FString AppName;                // -Name=<string>
	FString ExeFilename;            // -ExeFilename=<string>
	FString EngineName;             // -Engine=<string>
	FString JobListFile;            // -JobListFile=<path>   where to write the job list
	FString AdapterFamily;          // -AdapterFamily=<name> single-family override (bypasses profile)
	uint64  ABI             = 0;    // -ABI=<uint64>         ABI to use with -AdapterFamily (0 = all reported)
	FString CompileProfileFile;     // -CompileProfileFile=<path>
	FString ProfileName;            // -Profile=<name>
	bool    bListOnly       = false;// -ListOnly             print discovery and exit
	bool    bLocalAdapter   = false;// -LocalAdapter         restrict to installed GPU families
	int32   CompressChunkSizeMB = ASDCore::DefaultCompressChunkSizeMB; // -CompressChunkSize=<MB>  forwarded into job-list Common
	bool    bUseDDCCache    = false;// -DDCCache             forwarded into job-list Common; opt-in DDC caching at compile time
};


//--------------------------------------------------------------------------------------------------
// SODB input collection.
//--------------------------------------------------------------------------------------------------

/** Resolve SODBPath (single file or directory) into a flat list of absolute .sodb file paths. */
static int32 CollectSODBFiles(const FString& SODBPath, TArray<FString>& OutSODBFiles)
{
	if (FPaths::FileExists(SODBPath))
	{
		OutSODBFiles.Add(FPaths::ConvertRelativePathToFull(SODBPath));
	}
	else if (FPaths::DirectoryExists(SODBPath))
	{
		IFileManager::Get().FindFiles(OutSODBFiles, *SODBPath, TEXT(".sodb"));
		for (FString& File : OutSODBFiles)
		{
			File = FPaths::ConvertRelativePathToFull(SODBPath / File);
		}
	}
	else
	{
		UE_LOGF(LogASDTool, Error, "SODBPath '%ls' is not a valid file or directory", *SODBPath);
		return 1;
	}

	if (OutSODBFiles.IsEmpty())
	{
		UE_LOGF(LogASDTool, Error, "No .sodb files found at '%ls'", *SODBPath);
		return 1;
	}

	UE_LOGF(LogASDTool, Display, "Found %d SODB file(s)", OutSODBFiles.Num());
	return 0;
}

//--------------------------------------------------------------------------------------------------
// Job-list construction. BuildCompileJobsForFamily emits one or more FASDCompileJobItem entries
// for a single (Plugin, Family) pair, applying the -AdapterFamily/-ABI/-LocalAdapter filters.
//--------------------------------------------------------------------------------------------------

static void BuildCompileJobsForFamily(
	const FSetupArgs& Args,
	const FCompilerPlugin& Plugin,
	const FAdapterFamily& Family,
	const TArray<FLocalAdapterInfo>& LocalAdapters,
	const TArray<FString>& SODBFiles,
	TArray<ASDCore::FASDCompileJobItem>& OutJobs)
{
	// -AdapterFamily / -ABI: skip mismatched families; with -ABI, require an exact match so only
	// the one correct DLL is selected (not every DLL that covers the family).
	if (!Args.AdapterFamily.IsEmpty())
	{
		if (Family.Name != Args.AdapterFamily)
		{
			return;
		}
		if (Args.ABI != 0 && !Family.ABIVersions.Contains(Args.ABI))
		{
			return;
		}
	}
	else if (Args.bLocalAdapter)
	{
		// Keep only families that match an installed GPU and overlap its supported ABI range.
		bool bMatchesLocal = false;
		for (const FLocalAdapterInfo& LocalAdapter : LocalAdapters)
		{
			if (Family.Name != LocalAdapter.FamilyName)
			{
				continue;
			}
			for (uint64 PluginABI : Family.ABIVersions)
			{
				if (PluginABI >= LocalAdapter.MinABIVersion && PluginABI <= LocalAdapter.MaxABIVersion)
				{
					bMatchesLocal = true;
					break;
				}
			}
			if (bMatchesLocal)
			{
				break;
			}
		}
		if (!bMatchesLocal)
		{
			return;
		}
	}

	// Use forced ABI if specified, otherwise iterate all ABIs the plugin reports for this family.
	TArray<uint64> ABIsToCompile;
	if (!Args.AdapterFamily.IsEmpty() && Args.ABI != 0)
	{
		ABIsToCompile.Add(Args.ABI);
	}
	else
	{
		ABIsToCompile = Family.ABIVersions;
	}

	FString SafeFamilyName = Family.Name;
	SafeFamilyName.ReplaceCharInline(TCHAR(':'), TCHAR('_'));

	for (uint64 ABI : ABIsToCompile)
	{
		for (const FString& SODBFile : SODBFiles)
		{
			const FString SODBName = FPaths::GetBaseFilename(SODBFile);
			ASDCore::FASDCompileJobItem Job;
			Job.AdapterFamily   = Family.Name;
			Job.ABI             = ABI;
			Job.SODBPath        = SODBFile;
			Job.SODBName        = SODBName;
			Job.OutputPath      = Args.OutputDir / SafeFamilyName / FString::Printf(TEXT("abi_%llu"), ABI) / (SODBName + TEXT(".psdb"));
			Job.PluginDLL       = Plugin.DllPath;
			Job.IHV             = Plugin.IHVName;
			Job.CompilerVersion = Plugin.CompilerVersion;
			OutJobs.Add(MoveTemp(Job));
		}
	}
}

//--------------------------------------------------------------------------------------------------
// Compile-profile filter. Applied to a pre-built FASDCompileJobItem array; lives here (not in
// ASDCompileProfile.cpp) because it needs access to the discovered plugins.
//--------------------------------------------------------------------------------------------------

static const TCHAR* LatestToken = TEXT("Latest");

/** Compare dot-separated numeric versions component-wise. Returns -1, 0, or 1. Assumes numeric
 *  components; if an IHV ships a non-numeric folder name, list it explicitly in the profile JSON
 *  instead of using "Latest". */
static int32 CompareVersionStrings(const FString& A, const FString& B)
{
	TArray<FString> PartsA;
	TArray<FString> PartsB;
	A.ParseIntoArray(PartsA, TEXT("."));
	B.ParseIntoArray(PartsB, TEXT("."));
	const int32 Count = FMath::Max(PartsA.Num(), PartsB.Num());
	for (int32 i = 0; i < Count; ++i)
	{
		const uint64 NA = (i < PartsA.Num()) ? FCString::Strtoui64(*PartsA[i], nullptr, 10) : 0;
		const uint64 NB = (i < PartsB.Num()) ? FCString::Strtoui64(*PartsB[i], nullptr, 10) : 0;
		if (NA < NB) return -1;
		if (NA > NB) return  1;
	}
	return 0;
}

/** Resolve the "Latest" token to the newest CompilerVersion per IHV. */
static TSet<FString> ResolveLatestDriverVersions(const TArray<FCompilerPlugin>& Plugins)
{
	TMap<FString, FString> LatestPerIHV;
	for (const FCompilerPlugin& Plugin : Plugins)
	{
		FString* Existing = LatestPerIHV.Find(Plugin.IHVName);
		if (Existing == nullptr || CompareVersionStrings(Plugin.CompilerVersion, *Existing) > 0)
		{
			LatestPerIHV.Add(Plugin.IHVName, Plugin.CompilerVersion);
		}
	}

	TSet<FString> Result;
	for (const TPair<FString, FString>& Pair : LatestPerIHV)
	{
		Result.Add(Pair.Value);
	}
	return Result;
}

static bool ApplyCompileProfile(
	const FASDCompileProfile& Profile,
	const TArray<FCompilerPlugin>& Plugins,
	TArray<ASDCore::FASDCompileJobItem>& Jobs,
	FString& OutError)
{
	// LoadCompileProfile dispatches Disabled / LocalAdapter via its enum result; only filter-mode
	// profiles reach here.
	checkf(Profile.bEnabled,       TEXT("ApplyCompileProfile called with a disabled profile"));
	checkf(!Profile.bLocalAdapter, TEXT("ApplyCompileProfile called with a LocalAdapter profile"));

	// --- Adapter family axis ---
	TSet<FString> FamilyFilter(Profile.AdapterFamilyList);
	if (Profile.AdapterFamilyMode != EASDAxisMode::NoFilter)
	{
		TSet<FString> KnownFamilies;
		for (const FCompilerPlugin& Plugin : Plugins)
		{
			for (const FAdapterFamily& Family : Plugin.Families)
			{
				KnownFamilies.Add(Family.Name);
			}
		}
		for (const FString& Name : FamilyFilter)
		{
			if (!KnownFamilies.Contains(Name))
			{
				// Possible typo, or the family exists for the IHV but isn't installed locally.
				UE_LOGF(LogASDTool, Display,
					"Profile '%ls': adapter family '%ls' is not provided by any discovered plugin "
					"(possible typo, or the family is not installed on this machine -- ignoring).",
					*Profile.Name, *Name);
			}
		}
	}

	// --- Driver version axis ---
	TSet<FString> DriverFilter;
	bool bDriverHasLatestToken = false;
	for (const FString& Entry : Profile.DriverVersionList)
	{
		if (Entry.Equals(LatestToken, ESearchCase::IgnoreCase))
		{
			bDriverHasLatestToken = true;
		}
		else
		{
			DriverFilter.Add(Entry);
		}
	}
	if (bDriverHasLatestToken)
	{
		TSet<FString> Latest = ResolveLatestDriverVersions(Plugins);
		DriverFilter.Append(Latest.Array());
	}
	if (Profile.DriverVersionMode != EASDAxisMode::NoFilter)
	{
		TSet<FString> KnownVersions;
		for (const FCompilerPlugin& Plugin : Plugins)
		{
			KnownVersions.Add(Plugin.CompilerVersion);
		}
		for (const FString& Name : DriverFilter)
		{
			if (!KnownVersions.Contains(Name))
			{
				// Possible typo, or the driver isn't installed locally (same as adapter-family case).
				UE_LOGF(LogASDTool, Display,
					"Profile '%ls': driver version '%ls' is not provided by any discovered plugin "
					"(possible typo, or the driver is not installed on this machine -- ignoring).",
					*Profile.Name, *Name);
			}
		}
	}

	// Apply the filter in place. TODO: ABI-range-aware filtering (currently filters on driver-
	// folder name only; multiple drivers sharing the same ABI all pass through).
	Jobs.RemoveAll([&](const ASDCore::FASDCompileJobItem& Job)
	{
		if (Profile.AdapterFamilyMode == EASDAxisMode::Supported)
		{
			if (!FamilyFilter.Contains(Job.AdapterFamily)) return true;
		}
		else if (Profile.AdapterFamilyMode == EASDAxisMode::Excluded)
		{
			if (FamilyFilter.Contains(Job.AdapterFamily))  return true;
		}

		if (Profile.DriverVersionMode == EASDAxisMode::Supported)
		{
			if (!DriverFilter.Contains(Job.CompilerVersion)) return true;
		}
		else if (Profile.DriverVersionMode == EASDAxisMode::Excluded)
		{
			if (DriverFilter.Contains(Job.CompilerVersion))  return true;
		}

		return false;
	});

	if (Jobs.IsEmpty())
	{
		OutError = FString::Printf(
			TEXT("Profile '%s': filter produced an empty job set. ")
			TEXT("Check Supported/Excluded lists against discovered plugins."),
			*Profile.Name);
		return false;
	}

	return true;
}

//--------------------------------------------------------------------------------------------------
// Command-line parsing.
//--------------------------------------------------------------------------------------------------

static void PrintSetupUsage()
{
	UE_LOGF(LogASDTool, Display, "setupcompilejobs: discover plugins + adapters, apply profile, write a compile job list");
	UE_LOGF(LogASDTool, Display, "");
	UE_LOGF(LogASDTool, Display, "Required flags:");
	UE_LOGF(LogASDTool, Display, "    -SODBPath=<file_or_dir>    Path to a single .sodb file or directory of .sodb files");
	UE_LOGF(LogASDTool, Display, "    -OutputDir=<dir>           Root output directory (used to compose per-job PSDB output paths)");
	UE_LOGF(LogASDTool, Display, "    -Name=<string>             Application name");
	UE_LOGF(LogASDTool, Display, "    -ExeFilename=<string>      Application exe filename");
	UE_LOGF(LogASDTool, Display, "    -PluginDir=<dir>           IHV compiler plugins directory (no default; provide explicitly)");
	UE_LOGF(LogASDTool, Display, "");
	UE_LOGF(LogASDTool, Display, "Job selection (one of these or -CompileProfileFile=):");
	UE_LOGF(LogASDTool, Display, "    -LocalAdapter              Only include adapter families matching installed GPU(s)");
	UE_LOGF(LogASDTool, Display, "    -AdapterFamily=<name>      Only include this adapter family (e.g. AMD_NAVI48:gfx1201)");
	UE_LOGF(LogASDTool, Display, "    -ABI=<uint64>              ABI version to use with -AdapterFamily (omit to use all reported)");
	UE_LOGF(LogASDTool, Display, "    -CompileProfileFile=<path> Project compile-profile JSON");
	UE_LOGF(LogASDTool, Display, "    -Profile=<name>            Named profile from the compile-profile JSON (falls back to DefaultProfile)");
	UE_LOGF(LogASDTool, Display, "");
	UE_LOGF(LogASDTool, Display, "Optional flags:");
	UE_LOGF(LogASDTool, Display, "    -JobListFile=<path>        Where to write the job list JSON (default: <OutputDir>/compile_job_list.json)");
	UE_LOGF(LogASDTool, Display, "    -Engine=<string>           Engine name override (default: derived from current engine version, e.g. UnrealEngine5.9)");
	UE_LOGF(LogASDTool, Display, "    -ListOnly                  Enumerate plugins and families, don't write a job list");
	UE_LOGF(LogASDTool, Display, "    -CompressChunkSize=<MB>    PSDB MinChunkSize forwarded to compilepsdbs workers (default %d, range [%d, %d]); bigger = better ratio + less parallelism",
		ASDCore::DefaultCompressChunkSizeMB, ASDCore::MinCompressChunkSizeMB, ASDCore::MaxCompressChunkSizeMB);
	UE_LOGF(LogASDTool, Display, "    -DDCCache                  Enable DDC caching of compiled PSOs (off by default; recorded in the job list and consumed by workers)");
	UE_LOGF(LogASDTool, Display, "    -Help                      Print this help message");
}

static bool ParseSetupArgs(FSetupArgs& OutArgs)
{
	const TCHAR* CmdLine = FCommandLine::Get();

	OutArgs.bListOnly      = FParse::Param(CmdLine, TEXT("ListOnly"));
	OutArgs.bLocalAdapter  = FParse::Param(CmdLine, TEXT("LocalAdapter"));
	OutArgs.bUseDDCCache   = FParse::Param(CmdLine, TEXT("DDCCache"));

	FParse::Value(CmdLine, TEXT("-SODBPath="),           OutArgs.SODBPath);
	FParse::Value(CmdLine, TEXT("-OutputDir="),          OutArgs.OutputDir);
	FParse::Value(CmdLine, TEXT("-PluginDir="),          OutArgs.PluginDir);
	FParse::Value(CmdLine, TEXT("-Name="),               OutArgs.AppName);
	FParse::Value(CmdLine, TEXT("-ExeFilename="),        OutArgs.ExeFilename);
	FParse::Value(CmdLine, TEXT("-Engine="),             OutArgs.EngineName);
	if (OutArgs.EngineName.IsEmpty())
	{
		OutArgs.EngineName = ASDCore::GetDefaultEngineName();
		UE_LOGF(LogASDTool, Display, "-Engine not specified, defaulting to '%ls' (derived from current engine version)", *OutArgs.EngineName);
	}
	FParse::Value(CmdLine, TEXT("-JobListFile="),        OutArgs.JobListFile);
	FParse::Value(CmdLine, TEXT("-AdapterFamily="),      OutArgs.AdapterFamily);
	FParse::Value(CmdLine, TEXT("-CompileProfileFile="), OutArgs.CompileProfileFile);
	FParse::Value(CmdLine, TEXT("-Profile="),            OutArgs.ProfileName);

	FString ABIStr;
	if (FParse::Value(CmdLine, TEXT("-ABI="), ABIStr))
	{
		OutArgs.ABI = FCString::Strtoui64(*ABIStr, nullptr, 10);
	}

	FString ChunkSizeStr;
	if (FParse::Value(CmdLine, TEXT("-CompressChunkSize="), ChunkSizeStr))
	{
		const int32 ChunkSize = FCString::Atoi(*ChunkSizeStr);
		if (ChunkSize < ASDCore::MinCompressChunkSizeMB || ChunkSize > ASDCore::MaxCompressChunkSizeMB)
		{
			UE_LOGF(LogASDTool, Error, "-CompressChunkSize=%d is out of range [%d, %d] MB",
				ChunkSize, ASDCore::MinCompressChunkSizeMB, ASDCore::MaxCompressChunkSizeMB);
			return false;
		}
		OutArgs.CompressChunkSizeMB = ChunkSize;
	}

	if (OutArgs.bLocalAdapter && !OutArgs.AdapterFamily.IsEmpty())
	{
		UE_LOGF(LogASDTool, Error, "-LocalAdapter and -AdapterFamily are mutually exclusive");
		return false;
	}

	// -ListOnly only discovers and prints; everything else needs the full arg set.
	if (!OutArgs.bListOnly)
	{
		struct FRequiredArg
		{
			const TCHAR* FlagName;
			const FString& Value;
		};
		const FRequiredArg RequiredArgs[] =
		{
			{ TEXT("-SODBPath="),    OutArgs.SODBPath    },
			{ TEXT("-OutputDir="),   OutArgs.OutputDir   },
			{ TEXT("-PluginDir="),   OutArgs.PluginDir   },
			{ TEXT("-Name="),        OutArgs.AppName     },
			{ TEXT("-ExeFilename="), OutArgs.ExeFilename },
		};
		bool bMissingArgs = false;
		for (const FRequiredArg& Required : RequiredArgs)
		{
			if (Required.Value.IsEmpty())
			{
				UE_LOGF(LogASDTool, Error, "Missing required flag: %ls", Required.FlagName);
				bMissingArgs = true;
			}
		}
		if (bMissingArgs)
		{
			PrintSetupUsage();
			return false;
		}

		const bool bExplicitTargetMode = OutArgs.bLocalAdapter || !OutArgs.AdapterFamily.IsEmpty();
		if (!bExplicitTargetMode && OutArgs.CompileProfileFile.IsEmpty())
		{
			UE_LOGF(LogASDTool, Error,
				"No -CompileProfileFile= specified and no explicit target (-LocalAdapter or -AdapterFamily). "
				"ASD compilation is opt-in per project; provide a profile file to compile.");
			return false;
		}
	}

	UE_LOGF(LogASDTool, Display, "Plugin dir:   %ls", *OutArgs.PluginDir);

	return true;
}

//--------------------------------------------------------------------------------------------------
// setupcompilejobs -- entry point.
//
// Parses args, optionally loads a compile profile, discovers plugins, enumerates installed local
// adapters when needed, collects SODBs, builds the job cross-product, applies the profile filter,
// and writes the job list JSON.
//--------------------------------------------------------------------------------------------------

int32 SetupCompileJobs()
{
	const TCHAR* CmdLine = FCommandLine::Get();

	if (FParse::Param(CmdLine, TEXT("h")) || FParse::Param(CmdLine, TEXT("help")))
	{
		PrintSetupUsage();
		return 0;
	}

	FSetupArgs Args;
	if (!ParseSetupArgs(Args))
	{
		return 1;
	}

	TOptional<FASDCompileProfile> Profile;
	switch (LoadCompileProfile(Args.CompileProfileFile, Args.ProfileName, Profile))
	{
	case EASDLoadProfileResult::NoProfileFile:
	case EASDLoadProfileResult::Loaded:
		break;
	case EASDLoadProfileResult::LocalAdapter:
		Args.bLocalAdapter = true;
		break;
	case EASDLoadProfileResult::Disabled:
		return 0;
	case EASDLoadProfileResult::Error:
		return 1;
	default:
		checkNoEntry();
		return 1;
	}

	TArray<FCompilerPlugin> Plugins;
	int32 TotalFamilies = 0;
	int32 Result = DiscoverAndEnumeratePlugins(Args.PluginDir, Plugins, TotalFamilies);
	if (Result != 0)
	{
		return Result;
	}
	if (Args.bListOnly)
	{
		// Whole point of -ListOnly is the verbose breakdown; print it and exit.
		LogDiscoveredPlugins(Plugins);
		return 0;
	}

	// LocalAdapters drives the family-restriction filter in BuildCompileJobsForFamily.
	TArray<FLocalAdapterInfo> LocalAdapters;
	if (Args.bLocalAdapter)
	{
		Result = EnumerateAndLogLocalAdapters(LocalAdapters);
		if (Result != 0)
		{
			return Result;
		}
	}

	TArray<FString> SODBFiles;
	Result = CollectSODBFiles(Args.SODBPath, SODBFiles);
	if (Result != 0)
	{
		return Result;
	}

	// Track the full (plugin, family, ABI, SODB) cross product so we can report how many were
	// dropped by the command-line and profile filters.
	int32 TotalCandidates = 0;
	for (const FCompilerPlugin& Plugin : Plugins)
	{
		for (const FAdapterFamily& Family : Plugin.Families)
		{
			TotalCandidates += Family.ABIVersions.Num() * SODBFiles.Num();
		}
	}

	TArray<ASDCore::FASDCompileJobItem> Jobs;
	for (const FCompilerPlugin& Plugin : Plugins)
	{
		for (const FAdapterFamily& Family : Plugin.Families)
		{
			BuildCompileJobsForFamily(Args, Plugin, Family, LocalAdapters, SODBFiles, Jobs);
		}
	}

	if (Profile.IsSet())
	{
		FString FilterError;
		if (!ApplyCompileProfile(*Profile, Plugins, Jobs, FilterError))
		{
			UE_LOGF(LogASDTool, Error, "%ls", *FilterError);
			return 1;
		}
	}

	if (Jobs.IsEmpty())
	{
		UE_LOGF(LogASDTool, Error, "No compile jobs produced. Check filters against discovered plugins.");
		return 1;
	}

	// Log the kept jobs. Skipped count covers everything dropped by -AdapterFamily / -ABI /
	// -LocalAdapter and the profile filter combined.
	const int32 NumSkipped = TotalCandidates - Jobs.Num();
	UE_LOGF(LogASDTool, Display, "Compile jobs to write: %d  (skipped %d of %d candidates)",
		Jobs.Num(), NumSkipped, TotalCandidates);
	for (const ASDCore::FASDCompileJobItem& Job : Jobs)
	{
		UE_LOGF(LogASDTool, Display, "  %ls/%ls  %-40ls  ABI %llu  %ls",
			*Job.IHV, *Job.CompilerVersion, *Job.AdapterFamily, Job.ABI, *Job.SODBName);
	}

	FString JobListPath = Args.JobListFile;
	if (JobListPath.IsEmpty())
	{
		JobListPath = FPaths::Combine(
			Args.OutputDir.IsEmpty() ? FPaths::ProjectSavedDir() : Args.OutputDir,
			TEXT("compile_job_list.json"));
	}

	ASDCore::FASDCompileJobList JobList;
	JobList.Common.AppName             = Args.AppName;
	JobList.Common.ExeFilename         = Args.ExeFilename;
	JobList.Common.EngineName          = Args.EngineName;
	JobList.Common.CompressChunkSizeMB = Args.CompressChunkSizeMB;
	JobList.Common.bUseDDCCache        = Args.bUseDDCCache;
	JobList.Jobs                       = MoveTemp(Jobs);

	FString WriteError;
	if (!ASDCore::WriteASDCompileJobList(JobListPath, JobList, WriteError))
	{
		UE_LOGF(LogASDTool, Error, "%ls", *WriteError);
		return 1;
	}

	UE_LOGF(LogASDTool, Display, "Job list written: %ls (%d jobs)", *JobListPath, JobList.Jobs.Num());
	return 0;
}

} // namespace ASDTool
