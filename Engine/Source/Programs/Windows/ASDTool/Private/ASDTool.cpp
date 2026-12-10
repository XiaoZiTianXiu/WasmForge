// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RequiredProgramMainCPPInclude.h"

#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/CString.h"
#include "HAL/PlatformTime.h"

#include "ASDToolCommands.h"

DEFINE_LOG_CATEGORY(LogASDTool);

// These macros are not properly defined by UBT for engine programs
#define IMPLEMENT_ENCRYPTION_KEY_REGISTRATION()
#define IMPLEMENT_SIGNING_KEY_REGISTRATION()
IMPLEMENT_APPLICATION(ASDTool, "ASDTool");

// Returns true for commands that should stay silent on the happy path. These are spawned-child
// workers where 128+ concurrent log lines would drown the dispatcher's output.
static bool IsSilentChildCommand(const TCHAR* Command)
{
	return !FCString::Stricmp(Command, TEXT("compilepsdbworker"));
}

int32 ASDMain()
{
	const TCHAR* CmdLine = FCommandLine::Get();

	// Parse command - first argument after the exe
	TArray<FString> Tokens;
	TArray<FString> Switches;
	FCommandLine::Parse(CmdLine, Tokens, Switches);

	if (Tokens.Num() < 1)
	{
		UE_LOGF(LogASDTool, Display, "ASDTool - Advanced Shader Delivery Tool");
		UE_LOGF(LogASDTool, Display, "");
		UE_LOGF(LogASDTool, Display, "Usage: ASDTool <command> [options]");
		UE_LOGF(LogASDTool, Display, "");
		UE_LOGF(LogASDTool, Display, "Commands:");
		UE_LOGF(LogASDTool, Display, "  generatesodb      Generate State Object Database (.sodb) for compute and graphics shaders");
		UE_LOGF(LogASDTool, Display, "  setupcompilejobs  Discover plugins + adapters, apply compile profile, write a compile job list");
		UE_LOGF(LogASDTool, Display, "  compilepsdbs      Dispatch one job from a compile job list -- spawns workers, merges, compresses");
		UE_LOGF(LogASDTool, Display, "  compilepso        Compile a single PSO from a job's SODB in-process (debug repro tool)");
		UE_LOGF(LogASDTool, Display, "  registerpsdbs     Register PSDBs with the D3D12 shader cache runtime");
		UE_LOGF(LogASDTool, Display, "");
		UE_LOGF(LogASDTool, Display, "Use 'ASDTool <command> -help' for more information on a specific command.");
		// compilepsdbworker is intentionally undocumented -- it's the spawned-child compile
		// loop, only invoked by the compilepsdbs dispatcher.
		return 1;
	}

	const TCHAR* Command = *Tokens[0];
	int32 RetCode = 0;

	if (!FCString::Stricmp(Command, TEXT("generatesodb")))
	{
		RetCode = ASDTool::GenerateSODBs();
	}
	else if (!FCString::Stricmp(Command, TEXT("setupcompilejobs")))
	{
		RetCode = ASDTool::SetupCompileJobs();
	}
	else if (!FCString::Stricmp(Command, TEXT("compilepsdbs")))
	{
		RetCode = ASDTool::CompilePSDBs();
	}
	else if (!FCString::Stricmp(Command, TEXT("compilepsdbworker")))
	{
		RetCode = ASDTool::CompilePSDBWorker();
	}
	else if (!FCString::Stricmp(Command, TEXT("compilepso")))
	{
		RetCode = ASDTool::CompilePSO();
	}
	else if (!FCString::Stricmp(Command, TEXT("registerpsdbs")))
	{
		RetCode = ASDTool::RegisterPSDBs();
	}
	else
	{
		UE_LOGF(LogASDTool, Error, "Unknown command: %ls", Command);
		RetCode = 1;
	}

	return RetCode;
}

INT32_MAIN_INT32_ARGC_TCHAR_ARGV()
{
	FTaskTagScope Scope(ETaskTag::EGameThread);
	ON_SCOPE_EXIT
	{
		LLM(FLowLevelMemTracker::Get().ProcessCommandLine(FCommandLine::Get()));
		RequestEngineExit(TEXT("Exiting"));
		FEngineLoop::AppPreExit();
		FModuleManager::Get().UnloadModulesAtShutdown();
		FEngineLoop::AppExit();
	};

	GEngineLoop.PreInit(ArgC, ArgV);
	double StartTime = FPlatformTime::Seconds();

	int32 RetCode = ASDMain();

	// Spawned worker children stay silent on success so the dispatcher's log doesn't get
	// drowned in 128+ near-identical "Total time" lines. Workers with errors write a
	// <output>.err sentinel that the dispatcher reads after harvest.
	TArray<FString> Tokens;
	TArray<FString> Switches;
	FCommandLine::Parse(FCommandLine::Get(), Tokens, Switches);
	const bool bSilentChild = (Tokens.Num() >= 1) && IsSilentChildCommand(*Tokens[0]);
	if (!bSilentChild)
	{
		UE_LOGF(LogASDTool, Display, "Total time: %.1f seconds", FPlatformTime::Seconds() - StartTime);
	}

	return RetCode;
}
