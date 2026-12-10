// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ASDToolCommands.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"

#include "ASDCompileJobList.h"
#include "ASDD3D12Utils.h"           // FPSODebugCompiler
#include "ASDToolUtil.h"             // FindAgilitySDKFile
#include "CompilerContext.h"
#include "SODBFile.h"

namespace ASDTool
{

// compilepso -- in-process debug compile tool. Compiles a single PSO, a batch from a .fail
// file, or every entry in the SODB (default), single-threaded, optionally with the D3D12
// debug layer. Designed for attach-the-debugger workflows. Flag list in PrintCompilePSOUsage().

struct FCompilePSOArgs
{
	FString JobListFile;
	int32   JobIndex   = INDEX_NONE;
	int32   PSOIndex   = INDEX_NONE;
	FString FailFile;
	bool    bDebug     = false;
};

static void PrintCompilePSOUsage()
{
	UE_LOGF(LogASDTool, Display, "compilepso: compile a single PSO from a job's SODB in-process for debugging");
	UE_LOGF(LogASDTool, Display, "");
	UE_LOGF(LogASDTool, Display, "Required flags:");
	UE_LOGF(LogASDTool, Display, "    -JobListFile=<path>       Job list JSON produced by setupcompilejobs");
	UE_LOGF(LogASDTool, Display, "    -JobIndex=<n>             Index of the job in that list");
	UE_LOGF(LogASDTool, Display, "");
	UE_LOGF(LogASDTool, Display, "Selection (default: compile every entry in the SODB):");
	UE_LOGF(LogASDTool, Display, "    -PSOIndex=<n>             Compile a single entry from the job's SODB");
	UE_LOGF(LogASDTool, Display, "    -FailFile=<path>          Compile every entry listed in a .fail file produced by compilepsdbs");
	UE_LOGF(LogASDTool, Display, "");
	UE_LOGF(LogASDTool, Display, "Optional flags:");
	UE_LOGF(LogASDTool, Display, "    -Debug                    Also run FPSODebugCompiler (D3D12 debug layer) on each entry");
	UE_LOGF(LogASDTool, Display, "    -Help                     Print this help message");
}

static bool ParseCompilePSOArgs(FCompilePSOArgs& OutArgs)
{
	const TCHAR* CmdLine = FCommandLine::Get();

	FParse::Value(CmdLine, TEXT("-JobListFile="), OutArgs.JobListFile);
	FParse::Value(CmdLine, TEXT("-FailFile="), OutArgs.FailFile);

	FString IntStr;
	if (FParse::Value(CmdLine, TEXT("-JobIndex="), IntStr))
	{
		OutArgs.JobIndex = FCString::Atoi(*IntStr);
	}
	if (FParse::Value(CmdLine, TEXT("-PSOIndex="), IntStr))
	{
		OutArgs.PSOIndex = FCString::Atoi(*IntStr);
	}

	OutArgs.bDebug = FParse::Param(CmdLine, TEXT("Debug"));

	if (OutArgs.JobListFile.IsEmpty() || OutArgs.JobIndex == INDEX_NONE)
	{
		UE_LOGF(LogASDTool, Error, "compilepso requires -JobListFile=<path> and -JobIndex=<N>.");
		PrintCompilePSOUsage();
		return false;
	}
	const bool bHavePSOIndex = (OutArgs.PSOIndex != INDEX_NONE);
	const bool bHaveFailFile = !OutArgs.FailFile.IsEmpty();
	if (bHavePSOIndex && bHaveFailFile)
	{
		UE_LOGF(LogASDTool, Error, "compilepso: -PSOIndex and -FailFile are mutually exclusive.");
		PrintCompilePSOUsage();
		return false;
	}
	return true;
}

/** Parse a fail file (one per line: "index=<n> hresult=0x<hex>"). Lines that don't match the
 *  expected shape are skipped with a warning. */
static bool ParseFailFile(const FString& Path, TArray<int32>& OutIndices)
{
	FString Contents;
	if (!FFileHelper::LoadFileToString(Contents, *Path))
	{
		UE_LOGF(LogASDTool, Error, "Failed to read fail file: %ls", *Path);
		return false;
	}

	TArray<FString> Lines;
	Contents.ParseIntoArrayLines(Lines);
	for (const FString& Line : Lines)
	{
		const FString Trimmed = Line.TrimStartAndEnd();
		if (Trimmed.IsEmpty() || Trimmed.StartsWith(TEXT("#")))
		{
			continue;
		}
		// Find "index=<n>" anywhere on the line.
		const int32 Eq = Trimmed.Find(TEXT("index="));
		if (Eq == INDEX_NONE)
		{
			UE_LOGF(LogASDTool, Warning, "Skipping unparseable fail-file line: '%ls'", *Trimmed);
			continue;
		}
		FString Tail  = Trimmed.RightChop(Eq + 6);
		const int32 Sp = Tail.Find(TEXT(" "));
		if (Sp != INDEX_NONE)
		{
			Tail = Tail.Left(Sp);
		}
		const int32 Idx = FCString::Atoi(*Tail);
		OutIndices.Add(Idx);
	}
	return true;
}

/** Compile a single FSODBEntry through Ctx (and optionally FPSODebugCompiler). Logs the result.
 *  Returns the HRESULT from the IHV compiler. */
static HRESULT CompileOne(
	FCompilerContext&     Ctx,
	FPSODebugCompiler*    DebugCompiler,
	const FSODBEntry&     Entry,
	int32                 PSOIndex)
{
	if (Entry.StreamData.IsEmpty())
	{
		UE_LOGF(LogASDTool, Error, "  PSO %d: entry has empty StreamData; cannot compile.", PSOIndex);
		return E_INVALIDARG;
	}

	D3D12_COMPILER_CACHE_GROUP_KEY GroupKey = {};
	GroupKey.pKey    = Entry.Key.GetData();
	GroupKey.KeySize = Entry.Key.Num();
	D3D12_PIPELINE_STATE_STREAM_DESC StreamDesc = Entry.GetDesc();

	const FString StageLabel = Entry.bIsGraphics ? TEXT("graphics") : TEXT("compute");
	UE_LOGF(LogASDTool, Display, "  PSO %d: %ls, key=%d bytes, stream=%d bytes, version=%u",
		PSOIndex, *StageLabel, Entry.Key.Num(), Entry.StreamData.Num(), Entry.Version);

	const HRESULT Hr = Ctx.Compiler->CompilePipelineState(&GroupKey, Entry.Version, &StreamDesc);
	UE_LOGF(LogASDTool, Display, "  PSO %d: IHV CompilePipelineState -> HRESULT 0x%08X (%ls)",
		PSOIndex, Hr, SUCCEEDED(Hr) ? TEXT("OK") : TEXT("FAILED"));

	if (DebugCompiler && DebugCompiler->IsReady())
	{
		// Drains any d3d-debug validation messages -- bool result is redundant with the
		// drained messages themselves (no message == OK).
		DebugCompiler->Compile(Entry.StreamData, FString::Printf(TEXT("PSO_%d"), PSOIndex));
	}

	return Hr;
}

int32 CompilePSO()
{
	const TCHAR* CmdLine = FCommandLine::Get();
	if (FParse::Param(CmdLine, TEXT("h")) || FParse::Param(CmdLine, TEXT("help")))
	{
		PrintCompilePSOUsage();
		return 0;
	}

	FCompilePSOArgs Args;
	if (!ParseCompilePSOArgs(Args))
	{
		return 1;
	}

	// Resolve the job we were told to run.
	ASDCore::FASDCompileJobList JobList;
	FString LoadError;
	if (!ASDCore::ReadASDCompileJobList(Args.JobListFile, JobList, LoadError))
	{
		UE_LOGF(LogASDTool, Error, "%ls", *LoadError);
		return 1;
	}
	if (!JobList.Jobs.IsValidIndex(Args.JobIndex))
	{
		UE_LOGF(LogASDTool, Error, "JobIndex %d is out of range (job list has %d entries)",
			Args.JobIndex, JobList.Jobs.Num());
		return 1;
	}

	const ASDCore::FASDCompileJobCommon& Common = JobList.Common;
	const ASDCore::FASDCompileJobItem&   Job    = JobList.Jobs[Args.JobIndex];

	UE_LOGF(LogASDTool, Display,
		"compilepso: job %d/%d, %ls ABI=%llu, plugin=%ls",
		Args.JobIndex, JobList.Jobs.Num(), *Job.AdapterFamily, Job.ABI, *Job.PluginDLL);

	// Read SODB. We always read the whole thing -- not worth optimising for this debug tool.
	TArray<FSODBEntry> SODBEntries;
	if (!ReadSODBEntries(Job.SODBPath, SODBEntries) || SODBEntries.IsEmpty())
	{
		UE_LOGF(LogASDTool, Error, "Failed to read SODB or no entries: %ls", *Job.SODBPath);
		return 1;
	}

	// Resolve which entry/entries to compile. Default = all entries in the SODB.
	TArray<int32> Indices;
	if (Args.PSOIndex != INDEX_NONE)
	{
		Indices.Add(Args.PSOIndex);
	}
	else if (!Args.FailFile.IsEmpty())
	{
		if (!ParseFailFile(Args.FailFile, Indices) || Indices.IsEmpty())
		{
			UE_LOGF(LogASDTool, Error, "Fail file empty or unreadable: %ls", *Args.FailFile);
			return 1;
		}
		UE_LOGF(LogASDTool, Display, "compilepso: %d entries from %ls", Indices.Num(), *Args.FailFile);
	}
	else
	{
		Indices.Reserve(SODBEntries.Num());
		for (int32 i = 0; i < SODBEntries.Num(); ++i) { Indices.Add(i); }
		UE_LOGF(LogASDTool, Display, "compilepso: compiling all %d SODB entries in-process%ls",
			Indices.Num(), Args.bDebug ? TEXT(" (with D3D12 debug layer)") : TEXT(""));
	}

	// Validate indices up front so we don't half-finish a batch.
	for (int32 Idx : Indices)
	{
		if (Idx < 0 || Idx >= SODBEntries.Num())
		{
			UE_LOGF(LogASDTool, Error, "PSO index %d out of range (SODB has %d entries)", Idx, SODBEntries.Num());
			return 1;
		}
	}

	// Build a single FCompilerContext targeting Job's plugin/family/ABI. Reused across
	// all entries in the loop below.
	const FString CompilerDllPath = FindAgilitySDKFile(TEXT("D3D12StateObjectCompiler.dll"));
	if (CompilerDllPath.IsEmpty())
	{
		UE_LOGF(LogASDTool, Error, "D3D12StateObjectCompiler.dll not found in AgilitySDK directories.");
		return 1;
	}

	D3D12_APPLICATION_DESC AppDesc = {};
	AppDesc.pExeFilename = *Common.ExeFilename;
	AppDesc.pName        = *Common.AppName;
	AppDesc.pEngineName  = *Common.EngineName;

	// Scratch PSDB path under .compilepso/ so we don't clobber the real output.
	const FString OutputDir = FPaths::GetPath(Job.OutputPath) / TEXT(".compilepso");
	IFileManager::Get().MakeDirectory(*OutputDir, true);
	const FString OutputPSDB = OutputDir / FString::Printf(TEXT("%s_repro.psdb"), *FPaths::GetBaseFilename(Job.OutputPath));
	if (FPaths::FileExists(OutputPSDB))
	{
		IFileManager::Get().Delete(*OutputPSDB);
	}

	FCompilerContext Ctx;
	FString CtxError;
	if (!Ctx.Initialize(CompilerDllPath, Job.PluginDLL, Job.AdapterFamily, Job.ABI,
		OutputPSDB, AppDesc, CtxError))
	{
		UE_LOGF(LogASDTool, Error, "Compiler setup failed: %ls", *CtxError);
		return 1;
	}

	// Optional debug layer.
	FPSODebugCompiler DebugCompiler;
	if (Args.bDebug)
	{
		if (!DebugCompiler.Init())
		{
			UE_LOGF(LogASDTool, Warning, "Debug layer init failed; continuing without it.");
		}
	}

	int32 NumOk     = 0;
	int32 NumFailed = 0;
	for (int32 Idx : Indices)
	{
		const HRESULT Hr = CompileOne(Ctx, Args.bDebug ? &DebugCompiler : nullptr,
			SODBEntries[Idx], Idx);
		if (SUCCEEDED(Hr)) { ++NumOk; } else { ++NumFailed; }
	}

	UE_LOGF(LogASDTool, Display, "");
	UE_LOGF(LogASDTool, Display, "=== compilepso Summary ===");
	UE_LOGF(LogASDTool, Display, "  Compiled OK:    %d", NumOk);
	UE_LOGF(LogASDTool, Display, "  Compile failed: %d", NumFailed);

	// Exit non-zero if any PSO failed -- useful for scripts detecting regressions.
	return (NumFailed == 0) ? 0 : 1;
}

};
