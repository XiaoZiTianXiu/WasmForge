// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealInsightsMCP.h"
#include "Daemon.h"
#include "LiveTrace.h"
#include "LocalIpc.h"
#include "McpProtocol.h"
#include "StdioProxy.h"
#include "TraceExport.h"
#include "Async/TaskGraphInterfaces.h"
#include "Containers/StringView.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTLS.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/DateTime.h"
#include "Misc/EngineVersion.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceFile.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Modules/ModuleManager.h"
#include "Templates/UniquePtr.h"
#include "UObject/UObjectBase.h"
#include "RequiredProgramMainCPPInclude.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <mmsystem.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"
#endif

#include <atomic>
#include <initializer_list>
#include <stdio.h>

DEFINE_LOG_CATEGORY(LogInsightsMCP);

IMPLEMENT_APPLICATION(UnrealInsightsMCP, "UnrealInsightsMCP");

namespace
{
	std::atomic<bool> bMcpLogTimestamps = false;

	// The log output file given by -abslog=<path> (if any)
	TUniquePtr<FOutputDeviceFile> AbsLogFile;
	constexpr FStringView AbsLogPrefix = TEXTVIEW("-abslog=");

	// First arguments that select an MCP server mode. The CLI's first argument is always the trace
	// file, so no CLI invocation starts with this prefix.
	constexpr const TCHAR* McpModePrefix = TEXT("-mcp-");
	constexpr const TCHAR* ProxyModeArgument = TEXT("-mcp-proxy");
	constexpr const TCHAR* DaemonModeArgument = TEXT("-mcp-daemon");

	bool IsAnyOf(const FString& Argument, std::initializer_list<const TCHAR*> Names)
	{
		for (const TCHAR* Name : Names)
		{
			if (Argument.Equals(Name, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	bool IsHelpArgument(const FString& Argument)
	{
		return IsAnyOf(Argument, { TEXT("-help"), TEXT("--help"), TEXT("-h"), TEXT("-?") });
	}

	bool IsVersionArgument(const FString& Argument)
	{
		return IsAnyOf(Argument, { TEXT("-version"), TEXT("--version") });
	}

	/** -version: the version and build, on stdout. */
	void PrintVersion()
	{
		const FMcpBuildInfo Build = GetMcpBuildInfo();
		const FString ExecutableTime = Build.ExecutableTime != FDateTime::MinValue() ? Build.ExecutableTime.ToIso8601() : FString(TEXT("unknown"));
		fprintf(stdout, "UnrealInsightsMCP %s (MCP protocol %s)\n", TCHAR_TO_UTF8(McpServerVersion), TCHAR_TO_UTF8(McpProtocolVersion));
		fprintf(stdout, "Build:      changelist %u, %s, %s\n", Build.Changelist, TCHAR_TO_UTF8(*Build.Branch), TCHAR_TO_UTF8(*Build.Configuration));
		fprintf(stdout, "Executable: %s\n", TCHAR_TO_UTF8(*Build.ExecutablePath));
		fprintf(stdout, "Modified:   %s\n", TCHAR_TO_UTF8(*ExecutableTime));
		fprintf(stdout, "Build id:   %s\n", TCHAR_TO_UTF8(*Build.BuildId));
		fflush(stdout);
	}

	// The TraceServices memory analyzers need two engine subsystems that a minimal Program
	// target does not auto-initialize:
	//  1. GConfig -- the symbol resolvers read SymbolSearchPaths from UnrealInsightsSettings.ini.
	//  2. The task graph -- FSymslibResolver dispatches async PDB/DWARF parsing via
	//     FFunctionGraphTask / ParallelFor, which assert if the task graph isn't running.
	// Initializing both lets the official IAnalysisService path resolve symbols on all
	// platforms (Symslib handles pdb + dwarf; not just Windows/DbgHelp).
	void StartServerSubsystems()
	{
		FConfigCacheIni::InitializeConfigSystem();

		GGameThreadId = FPlatformTLS::GetCurrentThreadId();
		FTaskGraphInterface::Startup(FPlatformMisc::NumberOfCores());
		FTaskGraphInterface::Get().AttachToThread(ENamedThreads::GameThread);
	}

	void StopServerSubsystems()
	{
		FTaskGraphInterface::Shutdown();
	}

	/** The engine's log lines from Display up, in the daemon log (stderr, see RunDaemon), one line each. */
	class FDaemonLogOutputDevice final : public FOutputDevice
	{
	public:
		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if ((Verbosity & ELogVerbosity::VerbosityMask) <= ELogVerbosity::Display)
			{
				McpLog(FString::Printf(TEXT("%s: %s"), *Category.ToString(), Message));
			}
		}

		virtual bool CanBeUsedOnAnyThread() const override
		{
			return true;
		}
	};

	FDaemonLogOutputDevice DaemonLogOutputDevice;

	// Writes out and closes the -abslog file. Every exit path calls it: RequestExit, and StopDaemonSubsystems in the daemon.
	void CloseAbsLogFile()
	{
		if (AbsLogFile)
		{
			GLog->Flush();
			GLog->RemoveOutputDevice(AbsLogFile.Get());
			AbsLogFile->TearDown();
			AbsLogFile.Reset();
		}
	}

	/**
	 * The daemon's init: GEngineLoop.PreInit instead of StartServerSubsystems, since the live trace tools need MessageBus,
	 * and MessageBus needs UObjects. PreInit also starts the config system and the task graph, and attaches this thread as
	 * GameThread. Only the daemon runs it: the single-process server's stdout is the protocol channel, and the CLI and the
	 * proxy need none of it.
	 */
	bool StartDaemonSubsystems()
	{
		// -NODEFAULTLOG: no log file of PreInit's own in the engine tree, which every daemon would share; the engine's log
		// lines go to the daemon log instead.
		const int32 PreInitResult = GEngineLoop.PreInit(TEXT("-NODEFAULTLOG"));
		if (PreInitResult != 0)
		{
			McpLog(FString::Printf(TEXT("Daemon: GEngineLoop.PreInit failed (%d)"), PreInitResult));
			return false;
		}
		ProcessNewlyLoadedUObjects();
		FModuleManager::Get().StartProcessingNewlyLoadedObjects();
		GLog->AddOutputDevice(&DaemonLogOutputDevice);
#if PLATFORM_WINDOWS
		// PreInit (FWindowsPlatformMisc::PlatformInit) raised the timer resolution to 1 ms for the process. Nothing here
		// needs it, and a daemon idles for hours: back to the default.
		timeEndPeriod(1);
#endif
		UE::InsightsMCP::LiveTrace::EnableInDaemon();
		return true;
	}

	void StopDaemonSubsystems()
	{
		// Release the trace controller and the bus before OnPreExit: Messaging checks that nothing still holds the bus.
		UE::InsightsMCP::LiveTrace::Shutdown();
		// Let the game thread finish latent tasks that depend on what is shut down below.
		FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
		RequestEngineExit(TEXT("UnrealInsightsMCP completed"));
		FEngineLoop::AppPreExit();
		FModuleManager::Get().UnloadModulesAtShutdown();
		GLog->RemoveOutputDevice(&DaemonLogOutputDevice);
		CloseAbsLogFile();
		FEngineLoop::AppExit();
	}

	// Every exit from main requests engine exit first. Otherwise a check fails during static
	// destruction (FTaskTagScope), and the static-initialization crash handler, which stays
	// installed because the program never runs PreInit, turns the exit code into 777006.
	void RequestExit()
	{
		RequestEngineExit(TEXT("UnrealInsightsMCP completed"));
		CloseAbsLogFile();
	}

	// The server modes also unload their modules (Sockets, TraceServices) before static destruction.
	void ShutDownModules()
	{
		RequestExit();
		FModuleManager::Get().UnloadModulesAtShutdown();
	}
}

void McpLog(const FString& Message)
{
	// One fprintf per line, so lines from different threads never interleave.
	if (bMcpLogTimestamps)
	{
		const FString Time = FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S.%s"));
		fprintf(stderr, "%s [%u] %s\n", TCHAR_TO_UTF8(*Time), FPlatformProcess::GetCurrentProcessId(), TCHAR_TO_UTF8(*Message));
	}
	else
	{
		fprintf(stderr, "%s\n", TCHAR_TO_UTF8(*Message));
	}
}

void SetMcpLogTimestamps(bool bEnable)
{
	bMcpLogTimestamps = bEnable;
}

FMcpBuildInfo GetMcpBuildInfo()
{
	FMcpBuildInfo Build;
	Build.Changelist = FEngineVersion::Current().GetChangelist();
	Build.Branch = FApp::GetBranchName();
	Build.Configuration = LexToString(FApp::GetBuildConfiguration());
	Build.ExecutablePath = FPlatformProcess::ExecutablePath();
	Build.ExecutableTime = IFileManager::Get().GetTimeStamp(*Build.ExecutablePath);
	Build.BuildId = McpHost::ComputeBuildId();
	return Build;
}

INT32_MAIN_INT32_ARGC_TCHAR_ARGV()
{
	// Empty-but-initialized, before any dispatch, on every path. "FCommandLine stays empty"
	// means set to "", NOT left unset: FCommandLine::Get() is Fatal if never set, and both the
	// server's config init and the CLI analysis path read it. Do NOT populate it from argv --
	// that would feed tokens into the config init below.
	FCommandLine::Set(TEXT(""));

	// -abslog=<full path>: the engine's log file argument, read here because FCommandLine is set
	// to "" above. It is removed from ArgC/ArgV, so every mode below gets its arguments without it.
	// The daemon's PreInit gets only -NODEFAULTLOG, so the engine never opens a log file of its own.
	TArray<TCHAR*> Arguments;
	for (int32 Index = 0; Index < ArgC; ++Index)
	{
		if (Index > 0 && FStringView(ArgV[Index]).StartsWith(AbsLogPrefix, ESearchCase::IgnoreCase))
		{
			if (!AbsLogFile)
			{
				AbsLogFile = MakeUnique<FOutputDeviceFile>(ArgV[Index] + AbsLogPrefix.Len());
				GLog->AddOutputDevice(AbsLogFile.Get());
			}
			continue;
		}
		Arguments.Add(ArgV[Index]);
	}
	ArgC = Arguments.Num();
	ArgV = Arguments.GetData();

	// Mode dispatch reads ArgC/ArgV directly, before any config-system / task-graph init. The first
	// argument selects the mode; environment variables configure the server modes.
	//  - No arguments: the MCP server on stdin/stdout, in this process.
	//  - -mcp-proxy: the stdio proxy, which forwards to the per-user daemon and starts it if needed.
	//  - -mcp-daemon: the daemon; only the proxy starts it.
	//  - -help (also -h, -?, --help) alone: the usage of every mode.
	//  - -version (also --version) alone: the version and build.
	//  - Either of them with other arguments: an error and the usage (exit code 1).
	//  - Anything else: one-shot CLI mode (byte-identical to today's TraceQuery.exe).
	if (ArgC == 1)
	{
		// Linux: a client that closes stdout makes a response fail, which the server reports, instead of killing it.
		McpHost::IgnoreBrokenPipeSignal();
		StartServerSubsystems();
		RunStdioServer();
		StopServerSubsystems();
		ShutDownModules();
		return 0;
	}

	const FString FirstArgument = ArgV[1];
	const bool bIsHelpArgument = IsHelpArgument(FirstArgument);
	const bool bIsVersionArgument = IsVersionArgument(FirstArgument);
	if (ArgC == 2 && bIsHelpArgument)
	{
		PrintCommandLineUsage();
		RequestExit();
		return 0;
	}
	if (ArgC == 2 && bIsVersionArgument)
	{
		PrintVersion();
		RequestExit();
		return 0;
	}
	if (bIsHelpArgument || bIsVersionArgument)
	{
		// With other arguments: an error.
		fprintf(stderr, "UnrealInsightsMCP: expected %s alone; got: %s %s%s\n", TCHAR_TO_UTF8(*FirstArgument),
			TCHAR_TO_UTF8(*FirstArgument), TCHAR_TO_UTF8(ArgV[2]), ArgC > 3 ? " ..." : "");
		fprintf(stderr, "\n");
		PrintCommandLineUsage();
		RequestExit();
		return 1;
	}

	if (FirstArgument.StartsWith(McpModePrefix, ESearchCase::IgnoreCase))
	{
		const bool bProxy = FirstArgument.Equals(ProxyModeArgument, ESearchCase::IgnoreCase);
		const bool bDaemon = FirstArgument.Equals(DaemonModeArgument, ESearchCase::IgnoreCase);
		if ((!bProxy && !bDaemon) || ArgC > 2)
		{
			// A wrong -mcp- argument, or a mode with other arguments: an error.
			fprintf(stderr, "UnrealInsightsMCP: expected %s or %s alone, or no arguments for the single-process MCP server; got: %s%s\n",
				TCHAR_TO_UTF8(ProxyModeArgument), TCHAR_TO_UTF8(DaemonModeArgument), TCHAR_TO_UTF8(*FirstArgument), ArgC > 2 ? " ..." : "");
			fprintf(stderr, "\n");
			PrintCommandLineUsage();
			RequestExit();
			return 1;
		}

		if (bDaemon)
		{
			if (!StartDaemonSubsystems())
			{
				RequestExit();
				return 1;
			}
			const int32 ExitCode = RunDaemon();
			StopDaemonSubsystems();
			return ExitCode;
		}

		// The proxy only forwards lines, so it needs neither the config system nor the task graph.
		const int32 ExitCode = RunStdioProxy();
		ShutDownModules();
		return ExitCode;
	}

	// One-shot CLI path: must NOT pay FConfigCacheIni::InitializeConfigSystem() or
	// FTaskGraphInterface::Startup() that the server modes run. Return TraceExportMain's
	// ETraceExportExit value directly as the process exit code -- a malformed invocation
	// therefore exits non-zero here and never falls through to server mode. Its error paths
	// return without requesting engine exit.
	const int32 ExitCode = TraceExportMain(ArgC, ArgV);
	RequestExit();
	return ExitCode;
}
