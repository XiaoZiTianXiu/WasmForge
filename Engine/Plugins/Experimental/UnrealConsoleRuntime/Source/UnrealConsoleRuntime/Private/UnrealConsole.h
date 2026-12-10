// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Logging/LogMacros.h"
#include "Templates/Function.h"

class IProcessSentinel;

// Forward-declared (fixed underlying type) to keep this widely-included header light — the definition lives
// in UnrealConsolePrologue.h, which UnrealConsoleStartup.cpp pulls in for the bring-up.
namespace UE::UnrealConsole { enum class EUnrealConsoleBootMode : uint8; }

DECLARE_LOG_CATEGORY_EXTERN(LogUnrealConsole, Log, All);

namespace UE::UnrealConsole
{
	/**
	 * Register how a system cleans up, from the function that starts it, so its startup and shutdown live in
	 * one place rather than as separate steps in FUnrealConsole::Startup and Shutdown. Shutdown runs each
	 * cleanup once, most recently registered first, before the engine and modules shut down, so a cleanup
	 * can still use everything that was running when its system started. A cleanup may itself register
	 * another, which runs next.
	 * Game thread only. Name identifies the cleanup in the log.
	 */
	void AddShutdownCleanup(const TCHAR* Name, TUniqueFunction<void()>&& Cleanup);
}

/**
 * Top-level program object for UnrealConsole. Owns the lifecycle of the
 * minimal engine subset we initialize, and dispatches between the available
 * run modes (-daemon TCP listener, -interactive via stdin, -run=<Commandlet>,
 * legacy import pipeline).
 *
 * Startup() and Shutdown() live in UnrealConsoleStartup.cpp.
 * Run() and its helpers live in UnrealConsoleRun.cpp.
 */
class FUnrealConsole
{
public:
	// Initialize the minimal engine subset. Mode selects the entry point: Standalone runs the low-level
	// bring-up here; EditorHost means the caller (UnrealEditor.exe -unrealconsole) already ran it, so we
	// skip to the plugin mounts + tail. See UnrealConsoleStartup.cpp. InCmdLine is the process command line.
	void Startup(const FString& InCmdLine, UE::UnrealConsole::EUnrealConsoleBootMode Mode);
	int Run();
	void Shutdown();

	// Run a commandlet from a command line containing -run=<Commandlet> [args].
	// Static and free of member state so MCP toolsets (UCHostToolset::RunCommandlet /
	// RunPython) can drive the same commandlet path the -daemon and -interactive loops
	// use. OutCapturedDiagnostics, when non-null, collects Warning/Error/Fatal log
	// lines emitted during the run.
	static int RunCommandletFromCmdLine(const FString& CmdLine, TArray<FString>* OutCapturedDiagnostics = nullptr);

private:
	int RunDaemon(const FString& StartupCommandLine);
	int RunInteractive(const FString& StartupCommandLine);
	int RunMcpIdle();

	// Sentinel marker for -mcp mode: a file other processes (the asset skills) read to
	// discover the live server's port/url/pid. Held for the process lifetime; the OS
	// auto-deletes it on exit or crash (Windows FILE_FLAG_DELETE_ON_CLOSE), so its mere
	// existence means the server is alive. The -daemon path writes its own marker instead.
	TSharedPtr<IProcessSentinel> McpSentinel;
};
