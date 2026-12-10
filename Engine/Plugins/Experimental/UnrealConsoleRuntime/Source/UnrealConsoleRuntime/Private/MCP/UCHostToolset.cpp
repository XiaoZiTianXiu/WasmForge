// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UCHostToolset.h"

#include "../ForeignContentMount.h"
#include "../UnrealConsole.h"
#include "../UnrealConsoleRendering.h"
#include "Commandlets/Commandlet.h"
#include "DynamicRHI.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/CoreMisc.h"
#include "Misc/DateTime.h"
#include "Misc/EngineVersion.h"
#include "Misc/Paths.h"
#include "Misc/StringOutputDevice.h"
#include "RHIStrings.h"
#include "UObject/Class.h"
#include "UObject/GarbageCollection.h"
#include "UObject/UObjectArray.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"

FUCMountPluginResult UUnrealConsoleHostToolset::MountPlugin(const FString& PluginName)
{
	FUCMountPluginResult Result;
	Result.PluginName = PluginName;

	const FString Trimmed = PluginName.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		Result.Error = TEXT("Plugin name was empty.");
		return Result;
	}

	TArray<FString> Mounted;
	const bool bOk = UE::ForeignContent::TryMountPluginByName(Trimmed, Result.Error, &Mounted);
	Result.bMounted = bOk;
	Result.MountedPaths = MoveTemp(Mounted);
	return Result;
}

void UUnrealConsoleHostToolset::EnableGarbageCollectionForLongLivedSession()
{
	// CloseDisregardForGC check()s on a second call; the flag it flips (GIsInitialLoad) is what
	// CollectGarbage silently early-outs on.
	if (!GUObjectArray.IsOpenForDisregardForGC())
	{
		return;
	}
	const double StartTime = FPlatformTime::Seconds();
	// End "initial load": assemble every class's reference-token stream, root the boot set, and
	// clear GIsInitialLoad. The curated boot runs in lazy-CDO mode
	// (SetPreCreateCompiledInClassDefaultObjects(false)), and — with the matching engine change —
	// stream assembly honors that: it builds each schema purely from property reflection WITHOUT
	// force-creating the class's CDO. That is what makes this safe in a monolithic build, where
	// force-creating CDOs would run constructors of classes whose modules the curated boot never
	// loaded (they reach for absent content or unloaded modules and crash). CDOs stay lazy and are
	// created on first GetDefault<T>(), after the boot set was rooted, so nothing roots them
	// directly. They stay reachable from their UClass, which is a GC root by construction
	// (RF_MarkAsRootSet, see ConstructUClassNoInitHelper) and reports ClassDefaultObject from
	// AddReferencedObjects. No Slate/DDC pre-init or out-of-lock pre-assembly is needed here
	// anymore precisely because no constructors run.
	GUObjectArray.CloseDisregardForGC();
	UE_LOGF(LogUnrealConsole, Display,
		"Garbage collection enabled for this long-lived session: token streams assembled, boot set rooted, CDOs left lazy (%.1fms).",
		(FPlatformTime::Seconds() - StartTime) * 1000.0);
}

FUCCollectGarbageResult UUnrealConsoleHostToolset::CollectGarbage()
{
	FUCCollectGarbageResult Result;
	if (GUObjectArray.IsOpenForDisregardForGC())
	{
		// Single-shot session: the collector was deliberately never brought up (see
		// EnableGarbageCollectionForLongLivedSession) and ::CollectGarbage would silently skip.
		// Report honestly instead of pretending a collection happened.
		return Result;
	}
	Result.NumObjectsBefore = GUObjectArray.GetObjectArrayNumMinusAvailable();
	const double StartTime = FPlatformTime::Seconds();
	// Global-scope collector, not this method (same name). Keep-standalone, like every editor
	// collect: an RF_NoFlags collect in an editor-context process also reclaims the UCLASS
	// OBJECTS of loaded-but-idle modules (only RF_Standalone protects them), after which the
	// module manager's post-GC cleanup unloads the "empty" DLL and the deferred class registry
	// dangles — re-touching such a module then re-registers its classes and fatals. Deleted
	// assets still purge: deletion clears their Standalone flag.
	::CollectGarbage(RF_Standalone, /*bPerformFullPurge*/ true);
	Result.DurationMs = float((FPlatformTime::Seconds() - StartTime) * 1000.0);
	Result.NumObjectsAfter = GUObjectArray.GetObjectArrayNumMinusAvailable();
	Result.bCollected = true;
	return Result;
}

TArray<FString> UUnrealConsoleHostToolset::ListCommandlets()
{
	TArray<FString> Names;
	UClass* CommandletBase = UCommandlet::StaticClass();
	for (TObjectIterator<UClass> It; It; ++It)
	{
		UClass* Class = *It;
		if (Class == CommandletBase)
		{
			continue;
		}
		if (Class->HasAnyClassFlags(CLASS_Abstract))
		{
			continue;
		}
		if (!Class->IsChildOf(CommandletBase))
		{
			continue;
		}
		FString Name = Class->GetName();
		if (Name.EndsWith(TEXT("Commandlet")))
		{
			Name.LeftChopInline(10, EAllowShrinking::No);
		}
		Names.Add(MoveTemp(Name));
	}
	Names.Sort();
	return Names;
}

FUCProcessInfo UUnrealConsoleHostToolset::GetProcessInfo()
{
	FUCProcessInfo Info;
	Info.Pid = (int32)FPlatformProcess::GetCurrentProcessId();
	Info.ExecutablePath = FPaths::ConvertRelativePathToFull(
		FString(FPlatformProcess::ExecutablePath()));
	Info.EngineVersion = FEngineVersion::Current().ToString();
	Info.NowUtc = FDateTime::UtcNow().ToIso8601();
	return Info;
}

FUCRunCommandletResult UUnrealConsoleHostToolset::RunCommandlet(const FString& CommandLine)
{
	// CommandLine is intentionally NOT sanitized: this is the general-purpose escape hatch that runs any
	// UCommandlet (the MCP equivalent of the -daemon's commandlet dispatch), so arbitrary engine switches
	// are the whole point. It is strictly more powerful than RunPython — RunPython's input guard is hygiene
	// for that typed convenience wrapper, not a security boundary. The MCP server binds 127.0.0.1 and the
	// entire toolset surface assumes a trusted local client; anyone who can reach it can already run any
	// commandlet (including PythonScript) and thus execute arbitrary code.
	FUCRunCommandletResult Result;

	const FString Trimmed = CommandLine.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		Result.Error = TEXT("Command line was empty.");
		return Result;
	}

	// Mirror the -daemon dispatch normalization: a bare "Foo [args]" becomes
	// "-run=Foo [args]"; anything already starting with '-' is passed through
	// unchanged so callers can hand over a full -run= line.
	FString CommandletInput = Trimmed;
	if (Trimmed[0] != TEXT('-'))
	{
		int32 SpaceIdx = INDEX_NONE;
		if (Trimmed.FindChar(TEXT(' '), SpaceIdx))
		{
			CommandletInput = FString::Printf(TEXT("-run=%s %s"),
				*Trimmed.Left(SpaceIdx), *Trimmed.Mid(SpaceIdx + 1));
		}
		else
		{
			CommandletInput = FString::Printf(TEXT("-run=%s"), *Trimmed);
		}
	}

	const double Start = FPlatformTime::Seconds();
	Result.ExitCode = FUnrealConsole::RunCommandletFromCmdLine(CommandletInput, &Result.Diagnostics);
	Result.DurationMs = (FPlatformTime::Seconds() - Start) * 1000.0;
	Result.bOk = (Result.ExitCode == 0);

	// Match the daemon's per-run hygiene: reclaim whatever the commandlet churned so this
	// long-lived process doesn't bloat across repeated runs. Global-scope collector (this class's
	// CollectGarbage tool shadows the name); keep-standalone — see that tool for why anything
	// looser unloads live modules out from under the class registry. Real only in long-lived
	// sessions (single-shot runs never brought the collector up and this silently skips — fine,
	// that process is about to exit).
	::CollectGarbage(RF_Standalone);

	return Result;
}

FUCRunCommandletResult UUnrealConsoleHostToolset::RunPython(const FString& ScriptPath)
{
	FUCRunCommandletResult Result;

	FString NormalizedPath = ScriptPath.TrimStartAndEnd();
	if (NormalizedPath.IsEmpty())
	{
		Result.Error = TEXT("Script path was empty.");
		return Result;
	}

	// Forward slashes dodge FParse::QuotedString's backslash-escape handling, so a
	// Windows "C:\..." path survives intact. Windows accepts '/' in file paths.
	NormalizedPath.ReplaceInline(TEXT("\\"), TEXT("/"), ESearchCase::CaseSensitive);

	// ScriptPath is an externally-supplied MCP argument embedded into a quoted -Script="..." value.
	// A double-quote would close that value early and let extra command-line args inject into the
	// commandlet dispatch. A legitimate file path never contains one, so reject it outright.
	if (NormalizedPath.Contains(TEXT("\""), ESearchCase::CaseSensitive))
	{
		Result.Error = TEXT("Script path contains an invalid character (double-quote).");
		return Result;
	}

	const FString CmdLine = FString::Printf(
		TEXT("-run=PythonScript -Script=\"%s\""), *NormalizedPath);

	const double Start = FPlatformTime::Seconds();
	Result.ExitCode = FUnrealConsole::RunCommandletFromCmdLine(CmdLine, &Result.Diagnostics);
	Result.DurationMs = (FPlatformTime::Seconds() - Start) * 1000.0;
	Result.bOk = (Result.ExitCode == 0);

	// See RunCommandlet's collect above.
	::CollectGarbage(RF_Standalone);

	return Result;
}

FUCExecConsoleCommandResult UUnrealConsoleHostToolset::ExecConsoleCommand(const FString& Command)
{
	FUCExecConsoleCommandResult Result;

	const FString Trimmed = Command.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		Result.Error = TEXT("Console command was empty.");
		return Result;
	}
	Result.Command = Trimmed;

	// Capture whatever the command prints (CVar value reports, command output) so it comes back in the
	// reply instead of only landing in the log.
	FStringOutputDevice Capture;
	Capture.SetAutoEmitLineTerminator(true);

	// Headless dispatch, mirroring MultiUserServer's console executor: the console manager handles CVars
	// and FAutoConsoleCommand-style commands; self-registered execs catch the rest. There is no World and
	// no live GEngine to route through during the -mcp idle loop, so this is the full path that's reachable.
	UWorld* World = nullptr;
	bool bHandled = IConsoleManager::Get().ProcessUserConsoleInput(*Trimmed, Capture, World);
	if (!bHandled)
	{
		bHandled |= FSelfRegisteringExec::StaticExec(World, *Trimmed, Capture);
	}

	Result.bHandled = bHandled;
	Result.Output = MoveTemp(Capture);
	Result.bOk = true;
	return Result;
}

FUCEnableRenderingResult UUnrealConsoleHostToolset::EnableRendering()
{
	FUCEnableRenderingResult Result;
	const double Start = FPlatformTime::Seconds();
	Result.bOk = UE::UnrealConsole::EnsureRendering(&Result.Error);
	Result.DurationMs = (FPlatformTime::Seconds() - Start) * 1000.0;
	if (Result.bOk)
	{
		Result.RHIName = GDynamicRHI->GetName();
		Result.ShaderPlatform = LexToString(GMaxRHIShaderPlatform);
	}
	return Result;
}

FUCShutdownResult UUnrealConsoleHostToolset::Shutdown()
{
	FUCShutdownResult Result;
	UE_LOGF(LogUnrealConsole, Display, "Shutdown requested via MCP; exiting after this reply.");
	// The -mcp idle loop (RunMcpIdle) polls IsEngineExitRequested() each tick and returns,
	// which runs normal teardown and drops the sentinel marker.
	RequestEngineExit(TEXT("UnrealConsole MCP Shutdown tool"));
	Result.bOk = true;
	Result.Message = TEXT("Engine exit requested; process will terminate momentarily.");
	return Result;
}

#if UC_WITH_TOOLSETCORE
bool UUnrealConsoleHostToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}
#endif
