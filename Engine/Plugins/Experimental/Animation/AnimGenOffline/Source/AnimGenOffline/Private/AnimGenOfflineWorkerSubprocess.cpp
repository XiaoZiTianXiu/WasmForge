// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineWorkerSubprocess.h"

#include "AnimGenOfflineLog.h"
#include "Misc/Char.h"
#include "Misc/Paths.h"
#include "String/Find.h"

namespace UE::AnimGenOffline
{
	namespace WorkerSubprocess
	{
		// Words that mark a line as a problem worth seeing at the default log level.
		const TCHAR* const ProblemWords[] = {TEXT("warning"), TEXT("error"), TEXT("exception"), TEXT("failed"), TEXT("could not"), TEXT("cannot")};

		const TCHAR TracebackHeader[] = TEXT("Traceback (most recent call last)");
	}

	FAnimGenOfflineWorkerSubprocess::~FAnimGenOfflineWorkerSubprocess()
	{
		Terminate();

		// A process that is still exiting after the terminate keeps its handles, so release them here.
		if (bIsLaunched)
		{
			Release();
		}
	}

	bool FAnimGenOfflineWorkerSubprocess::Launch(const FString& ExecutablePath, const FString& Arguments)
	{
		// A process that ended without an Update observing it is released first, so only a running one blocks the launch.
		if (bIsLaunched && !IsRunning())
		{
			Update();
		}
		if (!ensureMsgf(!bIsLaunched, TEXT("The worker subprocess is already launched.")))
		{
			return false;
		}

		if (!FPlatformProcess::CreatePipe(ReadPipe, WritePipe))
		{
			ReadPipe = nullptr;
			WritePipe = nullptr;
			return false;
		}

		constexpr bool bLaunchDetached = false;
		constexpr bool bLaunchHidden = true;
		constexpr bool bLaunchReallyHidden = true;
		ProcessHandle = FPlatformProcess::CreateProc(*ExecutablePath, *Arguments, bLaunchDetached, bLaunchHidden, bLaunchReallyHidden,
			nullptr, 0, *FPaths::RootDir(), WritePipe);
		if (!ProcessHandle.IsValid())
		{
			FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
			ReadPipe = nullptr;
			WritePipe = nullptr;
			return false;
		}

		bIsLaunched = true;
		bInTraceback = false;
		OutputBuffer.Reset();
		return true;
	}

	bool FAnimGenOfflineWorkerSubprocess::IsRunning() const
	{
		return bIsLaunched && FPlatformProcess::IsProcRunning(const_cast<FProcHandle&>(ProcessHandle));
	}

	void FAnimGenOfflineWorkerSubprocess::Terminate()
	{
		if (IsRunning())
		{
			UE_LOGF(LogAnimGenOffline, Log, "Terminating the inference worker process.");
			FPlatformProcess::TerminateProc(ProcessHandle, true);
		}
		Update();
	}

	bool FAnimGenOfflineWorkerSubprocess::Update()
	{
		if (!bIsLaunched)
		{
			return false;
		}

		OutputBuffer += FPlatformProcess::ReadPipe(ReadPipe);
		if (IsRunning())
		{
			ForwardOutput(false);
			return true;
		}

		// The process has ended, so read what it wrote last and forward everything, also an unterminated last line.
		OutputBuffer += FPlatformProcess::ReadPipe(ReadPipe);
		ForwardOutput(true);
		Release();
		return false;
	}

	FAnimGenOfflineWorkerSubprocess::ELineSeverity FAnimGenOfflineWorkerSubprocess::ClassifyLine(FStringView Line)
	{
		using namespace WorkerSubprocess;

		if (bInTraceback)
		{
			// Frames and source lines of a traceback are indented, its final exception line is not.
			if (!Line.IsEmpty() && !FChar::IsWhitespace(Line[0]))
			{
				bInTraceback = false;
			}
			return ELineSeverity::Error;
		}
		if (Line.StartsWith(TracebackHeader))
		{
			bInTraceback = true;
			return ELineSeverity::Error;
		}
		for (const TCHAR* ProblemWord : ProblemWords)
		{
			if (UE::String::FindFirst(Line, ProblemWord, ESearchCase::IgnoreCase) != INDEX_NONE)
			{
				return ELineSeverity::Warning;
			}
		}
		return ELineSeverity::Verbose;
	}

	void FAnimGenOfflineWorkerSubprocess::ForwardOutput(bool bFlushPartialLine)
	{
		const FStringView Output(OutputBuffer);
		int32 LineStart = 0;
		for (int32 CharIndex = 0; CharIndex < Output.Len(); ++CharIndex)
		{
			const TCHAR Character = Output[CharIndex];
			if (Character != TEXT('\r') && Character != TEXT('\n'))
			{
				continue;
			}

			// A carriage return at the end of a read can be the first half of a line break, so it waits for the next read.
			if (Character == TEXT('\r') && CharIndex + 1 == Output.Len() && !bFlushPartialLine)
			{
				break;
			}
			ForwardLine(Output.Mid(LineStart, CharIndex - LineStart));
			if (Character == TEXT('\r') && CharIndex + 1 < Output.Len() && Output[CharIndex + 1] == TEXT('\n'))
			{
				++CharIndex;
			}
			LineStart = CharIndex + 1;
		}
		if (bFlushPartialLine && LineStart < Output.Len())
		{
			ForwardLine(Output.Mid(LineStart));
			LineStart = Output.Len();
		}
		OutputBuffer.RemoveAt(0, LineStart, EAllowShrinking::No);
	}

	void FAnimGenOfflineWorkerSubprocess::ForwardLine(FStringView Line)
	{
		switch (ClassifyLine(Line))
		{
		case ELineSeverity::Error:
			UE_LOGF(LogAnimGenOffline, Error, "Worker: %ls", *FString(Line));
			break;
		case ELineSeverity::Warning:
			UE_LOGF(LogAnimGenOffline, Warning, "Worker: %ls", *FString(Line));
			break;
		default:
			UE_LOGF(LogAnimGenOffline, Verbose, "Worker: %ls", *FString(Line));
			break;
		}
	}

	void FAnimGenOfflineWorkerSubprocess::Release()
	{
		FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
		ReadPipe = nullptr;
		WritePipe = nullptr;
		FPlatformProcess::CloseProc(ProcessHandle);
		bIsLaunched = false;
		bInTraceback = false;
		OutputBuffer.Reset();
	}
}
