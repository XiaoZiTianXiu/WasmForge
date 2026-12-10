// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasProcessLaunch.h"

#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "Containers/Array.h"
#include "Containers/StringConv.h"
#include "UnrealCanvasBridgeModule.h"

#if PLATFORM_MAC || PLATFORM_UNIX
#include <errno.h>
#include <sys/stat.h>
#endif

namespace UE::UnrealCanvasBridge::Private
{
	FString QuoteWindowsArgument(const FString& Argument)
	{
		const bool bNeedsQuotes = Argument.IsEmpty() || Algo::AnyOf(Argument, [](TCHAR Char)
		{
			return Char == TEXT(' ') || Char == TEXT('\t') || Char == TEXT('\n') || Char == TEXT('\v') || Char == TEXT('"');
		});
		if (!bNeedsQuotes)
		{
			return Argument;
		}

		FString Quoted = TEXT("\"");
		int32 Backslashes = 0;
		for (const TCHAR Char : Argument)
		{
			if (Char == TEXT('\\'))
			{
				++Backslashes;
				continue;
			}

			// Backslashes are literal unless a quote follows, where each pair reads as one.
			if (Char == TEXT('"'))
			{
				Quoted += FString::ChrN(Backslashes * 2 + 1, TEXT('\\'));
			}
			else
			{
				Quoted += FString::ChrN(Backslashes, TEXT('\\'));
			}
			Quoted.AppendChar(Char);
			Backslashes = 0;
		}
		Quoted += FString::ChrN(Backslashes * 2, TEXT('\\'));
		Quoted.AppendChar(TEXT('"'));
		return Quoted;
	}

	bool SurvivesPosixCommandLine(const FString& Argument)
	{
		if (Argument.StartsWith(TEXT(" "), ESearchCase::CaseSensitive)
			|| Argument.EndsWith(TEXT(" "), ESearchCase::CaseSensitive)
			|| Argument.Contains(TEXT("  "), ESearchCase::CaseSensitive))
		{
			return false;
		}
		return !Algo::AnyOf(Argument, [](TCHAR Char)
		{
			return Char == TEXT('"') || Char < TEXT(' ') || Char == TCHAR(0x7F);
		});
	}

	FString JoinCommandLine(TConstArrayView<FString> Arguments)
	{
		TArray<FString> Words;
		Words.Reserve(Arguments.Num());
		for (const FString& Argument : Arguments)
		{
#if PLATFORM_WINDOWS
			Words.Add(QuoteWindowsArgument(Argument));
#else
			const bool bNeedsQuotes = Argument.IsEmpty() || Argument.Contains(TEXT(" "), ESearchCase::CaseSensitive);
			Words.Add(bNeedsQuotes ? TEXT("\"") + Argument + TEXT("\"") : Argument);
#endif
		}
		return FString::Join(Words, TEXT(" "));
	}

	FString MakePosixLaunchScript(const FString& Exe, TConstArrayView<FString> Arguments)
	{
		// Inside single quotes nothing is special; a single quote itself closes, escapes and reopens.
		const auto QuoteWord = [](const FString& Word)
		{
			return TEXT("'") + Word.Replace(TEXT("'"), TEXT("'\\''"), ESearchCase::CaseSensitive) + TEXT("'");
		};

		FString Script = TEXT("exec ") + QuoteWord(Exe);
		for (const FString& Argument : Arguments)
		{
			Script += TEXT(" ") + QuoteWord(Argument);
		}
		Script += TEXT("\n");
		return Script;
	}

#if PLATFORM_MAC || PLATFORM_UNIX
	/**
	 * Whether Exe can be started, given an execute bit if it has none. CreateProc makes these checks
	 * of the program it starts, which for a script launch is /bin/sh.
	 */
	static bool PrepareScriptLaunchedProgram(const FString& Exe)
	{
		const FTCHARToUTF8 ExeUtf8(*Exe);
		struct stat ExeStat;
		if (stat(ExeUtf8.Get(), &ExeStat) != 0)
		{
			UE_LOGF(LogUnrealCanvasBridge, Error, "[UnrealCanvasBridge] Cannot launch %ls: it does not exist.", *Exe);
			return false;
		}
		if ((ExeStat.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH)) == 0 && chmod(ExeUtf8.Get(), ExeStat.st_mode | S_IXUSR) != 0)
		{
			UE_LOGF(LogUnrealCanvasBridge, Error, "[UnrealCanvasBridge] Cannot launch %ls: it is not executable, and setting its execute bit failed (errno %d).",
				*Exe, errno);
			return false;
		}
		return true;
	}
#endif

	FProcHandle CreateProcWithArguments(
		const FString& Exe,
		TConstArrayView<FString> Arguments,
		uint32* OutProcessId,
		void* PipeWriteChild,
		void* PipeStdErrChild)
	{
		const auto Launch = [OutProcessId, PipeWriteChild, PipeStdErrChild](const FString& Url, const FString& Params, void* PipeReadChild)
		{
			return FPlatformProcess::CreateProc(
				*Url,
				*Params,
				/*bLaunchDetached=*/false,
				/*bLaunchHidden=*/true,
				/*bLaunchReallyHidden=*/true,
				OutProcessId,
				/*PriorityModifier=*/0,
				/*OptionalWorkingDirectory=*/nullptr,
				PipeWriteChild,
				PipeReadChild,
				PipeStdErrChild);
		};

#if PLATFORM_MAC || PLATFORM_UNIX
		// Only when CreateProc would change an argument, so every other launch is what it was. macOS
		// clears DYLD_* variables when it starts /bin/sh, so the child then gets none of ours.
		if (!Algo::AllOf(Arguments, &SurvivesPosixCommandLine))
		{
			if (!PrepareScriptLaunchedProgram(Exe))
			{
				return FProcHandle();
			}

			// The shell reads the script from a pipe, so it is never a file anyone else could change.
			// It is written before the launch, and so must fit the pipe: one page is the least a Linux
			// pipe holds (past pipe-user-pages-soft), macOS's hold 16 KB, and a launch script is about
			// 1 KB. Then the write never waits on the shell, and while this end still holds the read
			// side no write raises SIGPIPE.
			constexpr int32 SmallestPipeBufferBytes = 4096;
			const FTCHARToUTF8 Script(*MakePosixLaunchScript(Exe, Arguments));
			void* ScriptReadPipe = nullptr;
			void* ScriptWritePipe = nullptr;
			if (Script.Length() > SmallestPipeBufferBytes
				|| !FPlatformProcess::CreatePipe(ScriptReadPipe, ScriptWritePipe, /*bWritePipeLocal=*/true))
			{
				UE_LOGF(LogUnrealCanvasBridge, Error, "[UnrealCanvasBridge] Cannot launch %ls: its arguments cannot be passed to a launch shell.", *Exe);
				return FProcHandle();
			}

			FProcHandle Handle;
			if (FPlatformProcess::WritePipe(ScriptWritePipe, reinterpret_cast<const uint8*>(Script.Get()), Script.Length()))
			{
				Handle = Launch(TEXT("/bin/sh"), TEXT("-s"), ScriptReadPipe);
			}
			else
			{
				UE_LOGF(LogUnrealCanvasBridge, Error, "[UnrealCanvasBridge] Cannot launch %ls: writing its launch script to the shell failed.", *Exe);
			}
			FPlatformProcess::ClosePipe(ScriptReadPipe, ScriptWritePipe);
			return Handle;
		}
#endif

		return Launch(Exe, JoinCommandLine(Arguments), /*PipeReadChild=*/nullptr);
	}
}
