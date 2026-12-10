// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Install/UnrealCanvasChildProcess.h"

#include "Internationalization/Internationalization.h"
#include "Logging/LogMacros.h"
#include "Math/UnrealMathUtility.h"

#define LOCTEXT_NAMESPACE "UnrealCanvasInstall"

// Same category name and "[UnrealCanvasInstall]" line prefix as UnrealCanvasInstaller.cpp,
// so one log filter covers both. Declared in UnrealCanvasChildProcess.h and defined
// here once, because UnrealCanvasInstaller.cpp logs to it too and a per-file
// DEFINE_LOG_CATEGORY_STATIC in both collides under a unity build.
DEFINE_LOG_CATEGORY(LogUnrealCanvasInstall);

namespace UE::UnrealCanvasBridge
{
	FUnrealCanvasChildProcess::~FUnrealCanvasChildProcess()
	{
		if (ProcessHandle.IsValid())
		{
			FPlatformProcess::TerminateProc(ProcessHandle);
			FPlatformProcess::CloseProc(ProcessHandle);
		}
		ClosePipes();
	}

	bool FUnrealCanvasChildProcess::Launch(const FString& Exe, const FString& Args)
	{
		if (IsRunning())
		{
			return false;
		}

		if (!FPlatformProcess::CreatePipe(ReadPipe, WritePipe))
		{
			// Without this, CreateProc would still launch the child with a null
			// WritePipe: it would run to completion invisibly, since DrainOutput
			// no-ops on a null ReadPipe -- no progress, and no output on the
			// eventual failure card.
			// CreatePipe can fail *after* opening both handles (its
			// SetHandleInformation step), so close before nulling. ClosePipe
			// null-checks each handle, so this is safe when nothing was opened.
			ClosePipes();
			return false;
		}

		ProcessHandle = FPlatformProcess::CreateProc(
			*Exe, *Args, /*bLaunchDetached=*/false, /*bLaunchHidden=*/true,
			/*bLaunchReallyHidden=*/true, nullptr, 0, nullptr, WritePipe);

		if (!ProcessHandle.IsValid())
		{
			ClosePipes();
			return false;
		}

		return true;
	}

	void FUnrealCanvasChildProcess::AppendOutput(const FString& Chunk)
	{
		PendingOutput += Chunk;

		int32 NewlineIndex = INDEX_NONE;
		while (PendingOutput.FindChar(TEXT('\n'), NewlineIndex))
		{
			FString Line = PendingOutput.Left(NewlineIndex);
			PendingOutput.RightChopInline(NewlineIndex + 1, EAllowShrinking::No);
			Line.TrimEndInline();

			FString Remainder;
			if (TryGetProgressRemainder(Line, Remainder))
			{
				// "<InstallProgressTag> progress 42 Extracting"
				FString PercentToken;
				FString Message;
				if (!Remainder.Split(TEXT(" "), &PercentToken, &Message))
				{
					PercentToken = Remainder;
				}
				Progress = FMath::Clamp(FCString::Atoi(*PercentToken) / 100.0f, 0.0f, 1.0f);
				ProgressMessage = Message.IsEmpty()
					? LOCTEXT("Working", "Installing")
					: FText::FromString(Message);
				ProgressLineDelegate.ExecuteIfBound(Progress, Message);
			}
			else if (!Line.IsEmpty())
			{
				OutputLineDelegate.ExecuteIfBound(Line);
				OutputTail += Line + TEXT("\n");
				if (OutputTail.Len() > OutputTailLimit)
				{
					OutputTail.RightChopInline(OutputTail.Len() - OutputTailLimit, EAllowShrinking::No);
				}
				UE_LOGF(LogUnrealCanvasInstall, Log, "[UnrealCanvasInstall] %ls", *Line);
			}
		}
	}

	void FUnrealCanvasChildProcess::DrainOutput()
	{
		if (!ReadPipe)
		{
			return;
		}
		AppendOutput(FPlatformProcess::ReadPipe(ReadPipe));
	}

	bool FUnrealCanvasChildProcess::PollForExit(int32& OutExitCode)
	{
		if (!ProcessHandle.IsValid())
		{
			return false;
		}

		DrainOutput();

		if (FPlatformProcess::IsProcRunning(ProcessHandle))
		{
			return false;
		}

		int32 ReturnCode = -1;
		FPlatformProcess::GetProcReturnCode(ProcessHandle, &ReturnCode);
		FPlatformProcess::CloseProc(ProcessHandle);
		ProcessHandle.Reset();

		// The child can write its last lines and exit between the drain above and
		// the running test, so drain once more before the pipe goes away.
		DrainOutput();
		// A final error need not end in a newline. Deliver it before reporting exit.
		if (!PendingOutput.IsEmpty())
		{
			AppendOutput(TEXT("\n"));
		}
		ClosePipes();

		OutExitCode = ReturnCode;
		return true;
	}

	void FUnrealCanvasChildProcess::Reset()
	{
		if (IsRunning())
		{
			return;
		}

		PendingOutput.Empty();
		OutputTail.Empty();
		Progress = 0.0f;
		ProgressMessage = FText::GetEmpty();
	}

	void FUnrealCanvasChildProcess::ClosePipes()
	{
		if (ReadPipe || WritePipe)
		{
			FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
			ReadPipe = nullptr;
			WritePipe = nullptr;
		}
	}
}

#undef LOCTEXT_NAMESPACE
