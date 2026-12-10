// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Thin launcher for UnrealConsole.exe. All behavior (Startup / Run / Shutdown + MCP + run modes)
// lives in the UnrealConsoleRuntime plugin - statically linked here, and runtime-loaded by
// UnrealEditor.exe -unrealconsole - reached through IUnrealConsoleRuntimeModule. This file provides
// only the process entry point, the application-implementation boilerplate, and the crash handler.

#include "Misc/CoreDelegates.h"
#include "CoreMinimal.h"
#include "Async/TaskGraphInterfaces.h"
#include "HAL/PlatformStackWalk.h"
#include "Misc/CommandLine.h"
#include "Modules/ModuleManager.h"
#include "IUnrealConsoleRuntimeModule.h"

// IMPLEMENT_APPLICATION defines a global of this type. UnrealConsole drives no real engine loop (the
// runtime plugin owns the lifecycle), so a trivial stand-in satisfies the macro.
struct FUnrealConsoleEngineLoop {};
using FEngineLoop = FUnrealConsoleEngineLoop;
#if IS_PROGRAM
IMPLEMENT_APPLICATION(UnrealConsole, "UnrealConsole");
#elif defined(UE_PROJECT_NAME)
FEngineLoop GEngineLoop;
#else
IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultModuleImpl, UnrealConsole, "");
FEngineLoop GEngineLoop;
#endif

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
static LONG WINAPI UnrealConsoleCrashHandler(EXCEPTION_POINTERS* ExceptionInfo)
{
	static ANSICHAR StackTrace[65536];
	StackTrace[0] = 0;
	void* ContextWrapper = FPlatformStackWalk::MakeThreadContextWrapper(
		ExceptionInfo->ContextRecord, GetCurrentThread());
	FPlatformStackWalk::StackWalkAndDump(StackTrace, sizeof(StackTrace), 0, ContextWrapper);
	FPlatformStackWalk::ReleaseThreadContextWrapper(ContextWrapper);
	fprintf(stderr, "\n=== UnrealConsole Crash ===\nException: 0x%08lX at %p\n%s\n",
		ExceptionInfo->ExceptionRecord->ExceptionCode,
		ExceptionInfo->ExceptionRecord->ExceptionAddress,
		StackTrace);
	fflush(stderr);
	// UE 5.9: let the error listeners run first (the daemon deletes its marker there), so no client connects to a dead pid
	FCoreDelegates::OnHandleSystemError.Broadcast();
	TerminateProcess(GetCurrentProcess(), 3);
	return EXCEPTION_CONTINUE_SEARCH;
}
#include "Windows/HideWindowsPlatformTypes.h"
#elif PLATFORM_UNIX
#include "Unix/UnixPlatformCrashContext.h"
static void UnrealConsoleCrashHandler(const FGenericCrashContext& GenericContext)
{
	static ANSICHAR StackTrace[65536];
	StackTrace[0] = 0;
	FPlatformStackWalk::StackWalkAndDump(StackTrace, sizeof(StackTrace), 0, const_cast<FGenericCrashContext*>(&GenericContext));
	const FUnixCrashContext& Context = static_cast<const FUnixCrashContext&>(GenericContext);
	fprintf(stderr, "\n=== UnrealConsole Crash ===\nSignal: %d\n%s\n", Context.Signal, StackTrace);
	fflush(stderr);
	FCoreDelegates::OnHandleSystemError.Broadcast(); // UE 5.9: as above
	_exit(3);
}
#elif PLATFORM_MAC
#include "Mac/MacPlatformCrashContext.h"
#include "unistd.h"
static void UnrealConsoleCrashHandler(const FGenericCrashContext& GenericContext)
{
	static ANSICHAR StackTrace[65536];
	StackTrace[0] = 0;
	FPlatformStackWalk::StackWalkAndDump(StackTrace, sizeof(StackTrace), 0, const_cast<FGenericCrashContext*>(&GenericContext));
	const FMacCrashContext& Context = static_cast<const FMacCrashContext&>(GenericContext);
	fprintf(stderr, "\n=== UnrealConsole Crash ===\nSignal: %d\n%s\n", Context.Signal, StackTrace);
	fflush(stderr);
	FCoreDelegates::OnHandleSystemError.Broadcast(); // UE 5.9: as above
	_exit(3);
}
#endif

INT32_MAIN_INT32_ARGC_TCHAR_ARGV()
{
#if PLATFORM_WINDOWS
	::SetUnhandledExceptionFilter(UnrealConsoleCrashHandler);
#elif PLATFORM_UNIX || PLATFORM_MAC
	FPlatformMisc::SetCrashHandler(&UnrealConsoleCrashHandler);
#endif

	FTaskTagScope Scope(ETaskTag::EGameThread);
	GGameThreadId = FPlatformTLS::GetCurrentThreadId();
	GIsGameThreadIdInitialized = true;

	const FString CmdLine = FCommandLine::BuildFromArgV(TEXT(""), ArgC, ArgV, TEXT(""));

	// All the work lives in the runtime plugin. Standalone mode: Startup() does the full low-level
	// bring-up itself (nothing initialized yet), unlike the editor fast-boot which runs it before handoff.
	IUnrealConsoleRuntimeModule& Runtime =
		FModuleManager::LoadModuleChecked<IUnrealConsoleRuntimeModule>(TEXT("UnrealConsoleRuntime"));
	return Runtime.RunConsole(CmdLine, UE::UnrealConsole::EUnrealConsoleBootMode::Standalone);
}
