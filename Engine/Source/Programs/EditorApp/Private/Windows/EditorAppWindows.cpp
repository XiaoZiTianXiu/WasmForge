// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EditorAppMain.h"
#include "CoreGlobals.h"
#include "HAL/ExceptionHandling.h"
#include "HAL/PlatformMallocCrash.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Windows/WindowsHWrapper.h"
#include "LaunchEngineLoop.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/OutputDeviceError.h"
#include "Misc/Parse.h"
#include "PhysicsPublic.h"

#include <shellapi.h>

#include "Windows/AllowWindowsPlatformTypes.h"
	#include <ShObjIdl.h>
#include "Windows/HideWindowsPlatformTypes.h"

#if UE_BUILD_DEBUG
#include <crtdbg.h>
#endif

DEFINE_LOG_CATEGORY_STATIC(LogEditorAppWindows, Log, All);

// Drivers only read these from the executable: run on the high-performance GPU on hybrid laptops.
extern "C" { __declspec(dllexport) uint32 NvOptimusEnablement = 0x00000001; }
extern "C" { __declspec(dllexport) uint32 AmdPowerXpressRequestHighPerformance = 0x00000001; }

#if !defined(D3D12_CORE_ENABLED)
	#define D3D12_CORE_ENABLED 0
#endif

#if D3D12_CORE_ENABLED
#include "UnrealAgilitySDKLink.inl"
#endif

/** Static to avoid object unwinding errors in WinMain when SEH is enabled. */
static FString GSavedCommandLine;

/** Built from the wide arguments so non-ASCII paths survive; quoting follows FCommandLine::BuildFromArgV. */
static const TCHAR* BuildSavedCommandLine()
{
	int32 ArgC = 0;
	LPWSTR* ArgV = ::CommandLineToArgvW(::GetCommandLineW(), &ArgC);
	if (ArgV == nullptr)
	{
		// PreInit would read the exe path as a game name.
		return FCommandLine::RemoveExeName(::GetCommandLineW());
	}

	GSavedCommandLine = FCommandLine::BuildFromArgV(nullptr, ArgC, ArgV, nullptr);
	::LocalFree(ArgV);
	return *GSavedCommandLine;
}

// The startup helpers below mirror LaunchWindows.cpp, which does not export them.

static void InvalidParameterHandler(const TCHAR* Expression, const TCHAR* Function, const TCHAR* File, uint32 Line, uintptr_t Reserved)
{
	UE_LOGF(LogEditorAppWindows, Fatal, "SECURE CRT: Invalid parameter detected.\nExpression: %ls Function: %ls. File: %ls Line: %d\n",
		Expression ? Expression : TEXT("Unknown"),
		Function ? Function : TEXT("Unknown"),
		File ? File : TEXT("Unknown"),
		Line);
}

static void SetupWindowsEnvironment()
{
	_set_invalid_parameter_handler(InvalidParameterHandler);

#if UE_BUILD_DEBUG
	_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_DEBUG);
	_CrtSetDebugFillThreshold(0);
#endif
}

/**
 * Gives the app a taskbar identity of its own; the main frame puts the app's name and icon on it. Without one the
 * taskbar names the app after the executable's file description, "UnrealEditor" for every app built with the editor's
 * modules, and takes the name and icon of any shortcut to the executable. One ID per executable path keeps the same
 * app from two workspaces on separate taskbar buttons, as before. Has to run before the splash opens a window.
 */
static void SetAppUserModelId()
{
	const FString ExecutablePath = FString(FPlatformProcess::ExecutablePath()).ToLower();
	const FString AppUserModelId = FString::Printf(TEXT("EpicGames.EditorApp.%ls.%08X"), FPlatformProcess::ExecutableName(), FCrc::StrCrc32(*ExecutablePath));
	if (FAILED(::SetCurrentProcessExplicitAppUserModelID(*AppUserModelId)))
	{
		UE_LOGF(LogEditorAppWindows, Warning, "Could not set the taskbar app ID '%ls'.", *AppUserModelId);
	}
}

/** Only the inner handler produces a correct callstack for a 64-bit executable. */
#ifdef _WIN64
static bool GEnableInnerException = true;
#else
static bool GEnableInnerException = false;
#endif

static int32 RunEditorAppGuarded(const TCHAR* CmdLine)
{
	int32 ErrorLevel = 0;
	if (GEnableInnerException)
	{
#if !PLATFORM_SEH_EXCEPTIONS_DISABLED
		__try
#endif
		{
			ErrorLevel = RunEditorApp(CmdLine);
		}
#if !PLATFORM_SEH_EXCEPTIONS_DISABLED
		__except (FPlatformMisc::GetCrashHandlingType() == ECrashHandlingType::Default ? (ReportCrash(GetExceptionInformation()), EXCEPTION_CONTINUE_SEARCH) : EXCEPTION_CONTINUE_SEARCH)
		{
			(void)0;
		}
#endif
	}
	else
	{
		ErrorLevel = RunEditorApp(CmdLine);
	}
	return ErrorLevel;
}

int32 WINAPI WinMain(_In_ HINSTANCE hInInstance, _In_opt_ HINSTANCE hPrevInstance, _In_ LPSTR lpCmdLine, _In_ int nShowCmd)
{
	SetupWindowsEnvironment();
	SetAppUserModelId();

	hInstance = hInInstance;

	const TCHAR* CmdLine = BuildSavedCommandLine();

	if (FParse::Param(CmdLine, TEXT("unattended")))
	{
		SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
	}

	const bool bNoExceptionHandler = FParse::Param(CmdLine, TEXT("noexceptionhandler"));
	const bool bIgnoreDebugger = FParse::Param(CmdLine, TEXT("IgnoreDebugger"));
	const bool bIsDebuggerPresent = FPlatformMisc::IsDebuggerPresent() && !bIgnoreDebugger;
	(void)bNoExceptionHandler;
	(void)bIsDebuggerPresent;

#ifdef _WIN64
	if (FParse::Param(CmdLine, TEXT("noinnerexception")) || bNoExceptionHandler)
	{
		GEnableInnerException = false;
	}
#endif

#if !UE_BUILD_SHIPPING
	if (FParse::Param(CmdLine, TEXT("crashreports")))
	{
		GAlwaysReportCrash = true;
	}
#endif

	int32 ErrorLevel = 0;

#if UE_BUILD_DEBUG
	if (!GAlwaysReportCrash)
#else
	if (bNoExceptionHandler || (bIsDebuggerPresent && !GAlwaysReportCrash))
#endif
	{
		ErrorLevel = RunEditorApp(CmdLine);
	}
	else
	{
#if !PLATFORM_SEH_EXCEPTIONS_DISABLED
		__try
#endif
		{
			GIsGuarded = true;
			ErrorLevel = RunEditorAppGuarded(CmdLine);
			GIsGuarded = false;
		}
#if !PLATFORM_SEH_EXCEPTIONS_DISABLED
		__except (FPlatformMisc::GetCrashHandlingType() == ECrashHandlingType::Default
			? (GEnableInnerException ? EXCEPTION_EXECUTE_HANDLER : ReportCrash(GetExceptionInformation()))
			: EXCEPTION_CONTINUE_SEARCH)
		{
			ErrorLevel = 1;
			if (GError)
			{
				GError->HandleError();
			}
			// Without these the process can hang on exit after a crash.
			TermGamePhys();
			FPlatformMallocCrash::Get().PrintPoolsUsage();
			FPlatformMisc::RequestExit(true, TEXT("EditorAppWinMain.ExceptionHandler"));
		}
#endif
	}

	FEngineLoop::AppExit();

	return ErrorLevel;
}
