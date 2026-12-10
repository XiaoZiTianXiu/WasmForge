// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "HAL/PlatformProcess.h"

namespace UE::UnrealCanvasBridge::Private
{
	/**
	 * One argument quoted the way a Windows program splits its command line (CommandLineToArgvW and
	 * the MSVC runtime), so it arrives as written: quoted when it holds whitespace or a quote or is
	 * empty, with a quote escaped and the backslashes before a quote doubled.
	 */
	FString QuoteWindowsArgument(const FString& Argument);

	/**
	 * Whether UE's Mac and Linux CreateProc pass this argument on unchanged. They take the
	 * arguments as one string and have no escapes: Mac splits it at every space and rejoins a
	 * quoted argument with single spaces, and both end a quoted argument at a quote. So an argument
	 * with a quote, a control character, two spaces in a row or a space at either end does not
	 * survive.
	 */
	bool SurvivesPosixCommandLine(const FString& Argument);

	/**
	 * The arguments as the one string CreateProc takes when every argument survives it: quoted for
	 * Windows there, elsewhere in double quotes when they hold a space. Also how a launch is logged.
	 */
	FString JoinCommandLine(TConstArrayView<FString> Arguments);

	/**
	 * A /bin/sh script that runs Exe with exactly these arguments in the shell's own process (exec),
	 * so the process id, pipes and process group CreateProc set up stay the child's. Every word is
	 * single-quoted, which the shell takes literally.
	 */
	FString MakePosixLaunchScript(const FString& Exe, TConstArrayView<FString> Arguments);

	/**
	 * Launch Exe (an absolute path) hidden, not detached, with each argument arriving as one
	 * argument, exactly as written. On Mac and Linux an argument CreateProc would change makes the
	 * launch start /bin/sh, which reads a MakePosixLaunchScript script from a pipe, after Exe gets
	 * the checks CreateProc would make of it; no process when the script cannot be passed. A program
	 * the shell then fails to start exits at once with the shell's error on stderr, as one failing
	 * at startup would. Otherwise, and on Windows, this is CreateProc with JoinCommandLine.
	 */
	FProcHandle CreateProcWithArguments(
		const FString& Exe,
		TConstArrayView<FString> Arguments,
		uint32* OutProcessId,
		void* PipeWriteChild,
		void* PipeStdErrChild);
}
