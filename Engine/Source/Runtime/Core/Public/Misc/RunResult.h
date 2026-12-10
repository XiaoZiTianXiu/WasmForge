// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/StringFwd.h"

/**
 * UE 5.9: the run result file and the UE_RUN marker contract (the harness side is
 * Engine/Extras/AgentTools/run/result_v1.py and markers.py, which merge this file as `process_result`).
 *
 * On when agent mode is on (Misc/AgentMode.h), or with -UERunHarness or -ResultFile=<path>. Then:
 *   - at exit (FCoreDelegates::OnExit) or on a fatal error or crash (FCoreDelegates::OnHandleSystemError) a strict-JSON file is
 *     written to -ResultFile=<path>, default <ProjectSaved>/Logs/<exe>-<pid>.result.json: exit code and reason, command line,
 *     build, start/end times, error and warning counts by category with the first distinct errors, suppressed dialogs,
 *     markers, the fatal message;
 *   - Marker() prints `UE_RUN <KIND> <rest> t=<ms>` (LogRun, Display) and appends the line to -UERunMarkerLog=<path>;
 *     t is ms since -UERunTimeOrigin=<epoch ms> when given (the harness passes its launch time), else since this process set up
 *     the result.
 * Exit codes (2.10): 0 ok, 1 error, 3 fatal or crash, 124 timeout, 125 no progress, 126 hang, 130 killed.
 * Watchdogs: -ExitTimeout=<s> (124), -NoProgressTimeout=<s> (125), -HangTimeout=<s> (126; see NoteGameThreadHeartBeat).
 */
namespace UE::RunResult
{
	enum class EExitCode : int32
	{
		Ok = 0,
		Error = 1,
		FatalOrCrash = 3,
		Timeout = 124,
		NoProgress = 125,
		Hang = 126,
		Killed = 130,
	};

	/** True when this process writes a result file and markers. */
	CORE_API bool IsEnabled();

	/** Prints and records `UE_RUN <Kind> <Rest> t=<ms>` (Kind: BOOT, READY, DONE, CONFIG, ERROR or a project event word). */
	CORE_API void Marker(const TCHAR* Kind, FStringView Rest);

	/** Records an exit request (FPlatformMisc::RequestExitWithStatus): its code becomes the result's exit code. */
	CORE_API void NoteExitRequest(int32 ReturnCode, const TCHAR* CallSite);

	/**
	 * records that the engine substituted or skipped something (Kind: a short id such as "default_material";
	 * Subject: the asset or file; Reason: why). Counted per kind into the result file ("fallbacks") and summarised at exit.
	 */
	CORE_API void NoteFallback(const TCHAR* Kind, FStringView Subject, FStringView Reason);

	/** Records a dialog that agent mode answered instead of showing it. */
	CORE_API void NoteSuppressedDialog(const TCHAR* Caption, const TCHAR* Text, const TCHAR* Answer);

	/**
	 * hang check: the game thread is alive. Called by FThreadHeartBeat::HeartBeat() on the game thread and at every
	 * FCoreDelegates::OnBeginFrame. The check arms at the first frame and exits 126 (reason "hang", all thread stacks in the
	 * log) when the game thread then goes -HangTimeout=<s> seconds without a heartbeat (agent mode default 300; 0 = off).
	 */
	CORE_API void NoteGameThreadHeartBeat();

	/** FThreadHeartBeat::SuspendHeartBeat/ResumeHeartBeat on the game thread pause the hang check (nestable). */
	CORE_API void SuspendHangCheck();
	CORE_API void ResumeHangCheck();

	/** Writes the result file now with this exit code and reason. Later calls overwrite it (the last exit path wins). */
	CORE_API void Write(int32 ExitCode, const TCHAR* Reason);

	namespace Private
	{
		/** Called by FCommandLine::Set: sets up the result (once) when agent mode, -UERunHarness or -ResultFile= asks for it. */
		CORE_API void Initialize(const TCHAR* CommandLine);

		/**
		 * Called once the project's log folder is final (FEngineLoop, after the output devices are set up): arms the
		 * no-allocation crash record on the default result path, so a crash before engine init still leaves a record.
		 * FPaths caches the saved folder on first use, so nothing may ask for it before this point.
		 */
		CORE_API void NoteLogDirectoryReady();
	}
}
