// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ASDToolUtil.h"
#include "ASDToolCommands.h"

#include "Misc/Paths.h"
#include "HAL/PlatformProcess.h"

namespace ASDTool
{

//--------------------------------------------------------------------------------------------------
// Process execution
//--------------------------------------------------------------------------------------------------

int32 RunProcess(const FString& ExePath, const FString& Args, FString& OutOutput, bool bLogOutput)
{
	if (!bLogOutput)
	{
		int32 ExitCode = -1;
		FString StdOut;
		FString StdErr;
		FPlatformProcess::ExecProcess(*ExePath, *Args, &ExitCode, &StdOut, &StdErr);
		OutOutput = StdOut;
		if (!StdErr.IsEmpty())
		{
			if (!OutOutput.IsEmpty()) OutOutput += TEXT("\n");
			OutOutput += StdErr;
		}
		return ExitCode;
	}

	// Streaming: use CreateProc with pipes so we can log output in real-time
	int32 ExitCode = -1;
	void* ReadPipe  = nullptr;
	void* WritePipe = nullptr;

	if (!FPlatformProcess::CreatePipe(ReadPipe, WritePipe))
	{
		UE_LOGF(LogASDTool, Error, "RunProcess: Failed to create pipe for '%ls'", *ExePath);
		return -1;
	}

	// NOTE: WritePipe is passed to CreateProc for the child's stdout and remains open in the parent
	// until ClosePipe at function exit. Ideally the parent would close its write-end immediately
	// after spawn to ensure proper EOF semantics, but FPlatformProcess does not expose a
	// CloseWritePipe API -- ClosePipe closes both ends together. This is a UE API limitation.
	// In practice the read loop terminates via IsProcRunning rather than EOF, so no hang occurs.
	FProcHandle Proc = FPlatformProcess::CreateProc(
		*ExePath, *Args,
		false,    // bLaunchDetached
		true,     // bLaunchHidden
		true,     // bLaunchReallyHidden
		nullptr,  // OutProcessID
		0,        // PriorityModifier
		nullptr,  // OptionalWorkingDirectory
		WritePipe);

	if (Proc.IsValid())
	{
		OutOutput.Empty();
		FString LineBuffer;
		FString LastProgressLine;

		while (FPlatformProcess::IsProcRunning(Proc))
		{
			FString NewOutput = FPlatformProcess::ReadPipe(ReadPipe);
			if (!NewOutput.IsEmpty())
			{
				OutOutput  += NewOutput;
				LineBuffer += NewOutput;

				// Process all complete lines (delimited by \n or \r)
				// The compiler uses \r for progress updates on the same line
				for (;;)
				{
					int32 NewlineIdx = INDEX_NONE;
					int32 CRIdx      = INDEX_NONE;
					LineBuffer.FindChar(TCHAR('\n'), NewlineIdx);
					LineBuffer.FindChar(TCHAR('\r'), CRIdx);

					int32 SplitIdx = INDEX_NONE;
					if      (NewlineIdx != INDEX_NONE && CRIdx != INDEX_NONE) { SplitIdx = FMath::Min(NewlineIdx, CRIdx); }
					else if (NewlineIdx != INDEX_NONE)                        { SplitIdx = NewlineIdx; }
					else if (CRIdx      != INDEX_NONE)                        { SplitIdx = CRIdx; }
					else                                                       { break; }

					FString Line = LineBuffer.Left(SplitIdx).TrimEnd();
					LineBuffer.RightChopInline(SplitIdx + 1);
					if (Line.IsEmpty())
					{
						continue;
					}

					// Detect progress lines (e.g. "00:00:01: 23 / 308") -- overwrite in console
					if (Line.Contains(TEXT(" / ")) && (Line[0] == TCHAR('0') || FChar::IsDigit(Line[0])))
					{
						FPlatformMisc::LocalPrint(*FString::Printf(TEXT("\r    %s    "), *Line));
						LastProgressLine = Line;
					}
					else
					{
						if (!LastProgressLine.IsEmpty())
						{
							FPlatformMisc::LocalPrint(TEXT("\r"));
							UE_LOGF(LogASDTool, Display, "    %ls", *LastProgressLine);
							LastProgressLine.Empty();
						}
						UE_LOGF(LogASDTool, Display, "    %ls", *Line);
					}
				}
			}
			FPlatformProcess::Sleep(0.05f);
		}

		FString FinalOutput = FPlatformProcess::ReadPipe(ReadPipe);
		if (!FinalOutput.IsEmpty())
		{
			OutOutput  += FinalOutput;
			LineBuffer += FinalOutput;
		}

		if (!LastProgressLine.IsEmpty())
		{
			FPlatformMisc::LocalPrint(TEXT("\r"));
			UE_LOGF(LogASDTool, Display, "    %ls", *LastProgressLine);
		}

		FString RemainingLine = LineBuffer.TrimEnd();
		if (!RemainingLine.IsEmpty())
		{
			UE_LOGF(LogASDTool, Display, "    %ls", *RemainingLine);
		}

		FPlatformProcess::GetProcReturnCode(Proc, &ExitCode);
		FPlatformProcess::CloseProc(Proc);
	}

	FPlatformProcess::ClosePipe(ReadPipe, WritePipe);
	return ExitCode;
}

//--------------------------------------------------------------------------------------------------
// AgilitySDK path helpers
//--------------------------------------------------------------------------------------------------

static FString GetAgilitySDKBinDir()
{
	return FPaths::ConvertRelativePathToFull(
		FPaths::EngineDir() / TEXT("Source/ThirdParty/Windows/AgilitySDK") / TEXT(AGILITY_SDK_VERSION_STRING) / TEXT("Binaries/x64"));
}

FString FindAgilitySDKFile(const FString& Filename)
{
	FString Path = GetAgilitySDKBinDir() / Filename;
	if (FPaths::FileExists(Path))
	{
		return Path;
	}
	UE_LOGF(LogASDTool, Warning, "AgilitySDK file not found: %ls", *Path);
	return FString();
}


} // namespace ASDTool
