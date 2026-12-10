// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UE 5.9 fixture: asks for every MessageBoxExt type and an FMessageDialog, then optionally ensures, fails a check or
// returns a code, so a harness can check that nothing modal appears, each dialog is logged and recorded, and the result file
// has the right exit code and reason.
//   UE59AgentModeTest.exe [-AgentMode | -unattended] [-ResultFile=<path>] [-TestEnsure] [-TestCheck] [-TestSleep=<s>] [-TestHang=<s> [-TestHangSuspended]] [-ReturnCode=<n>]
// Each answer prints a line `AGENTTEST <type> <answer>`; the run prints `AGENTTEST DONE` before it exits.

#include "RequiredProgramMainCPPInclude.h"
#include "HAL/ThreadHeartBeat.h"
#include "Misc/CoreDelegates.h"
#include "Misc/MessageDialog.h"
#include "Misc/Parse.h"
#include "Misc/RunResult.h"

DEFINE_LOG_CATEGORY_STATIC(LogUE59AgentModeTest, Log, All);

IMPLEMENT_APPLICATION(UE59AgentModeTest, "UE59AgentModeTest");

INT32_MAIN_INT32_ARGC_TCHAR_ARGV()
{
	FTaskTagScope Scope(ETaskTag::EGameThread);
	int32 ReturnCode = 0;
	ON_SCOPE_EXIT
	{
		RequestEngineExit(TEXT("Exiting"));
		FEngineLoop::AppPreExit();
		FModuleManager::Get().UnloadModulesAtShutdown();
		FEngineLoop::AppExit();
	};

	if (int32 Ret = GEngineLoop.PreInit(ArgC, ArgV))
	{
		return Ret;
	}
	UE::RunResult::Marker(TEXT("READY"), FStringView());

	static const EAppMsgType::Type Types[] = {
		EAppMsgType::Ok, EAppMsgType::YesNo, EAppMsgType::OkCancel, EAppMsgType::YesNoCancel, EAppMsgType::CancelRetryContinue,
		EAppMsgType::YesNoYesAllNoAll, EAppMsgType::YesNoYesAllNoAllCancel, EAppMsgType::YesNoYesAll };
	for (const EAppMsgType::Type Type : Types)
	{
		const EAppReturnType::Type Answer = FPlatformMisc::MessageBoxExt(Type, TEXT("UE 5.9 fixture: this box must not appear"), TEXT("UE59AgentModeTest"));
		UE_LOGF(LogUE59AgentModeTest, Display, "AGENTTEST MessageBoxExt(%d) %ls", int32(Type), LexToString(Answer));
	}
	const EAppReturnType::Type DialogAnswer = FMessageDialog::Open(EAppMsgType::YesNo, NSLOCTEXT("UE59AgentModeTest", "Dialog", "UE 5.9 fixture: FMessageDialog"));
	UE_LOGF(LogUE59AgentModeTest, Display, "AGENTTEST FMessageDialog %ls", LexToString(DialogAnswer));

	if (FParse::Param(FCommandLine::Get(), TEXT("TestEnsure")))
	{
		ensureMsgf(false, TEXT("UE 5.9 fixture ensure"));
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("TestCheck")))
	{
		checkf(false, TEXT("UE 5.9 fixture check"));
	}
	float SleepSeconds = 0.0f;
	if (FParse::Value(FCommandLine::Get(), TEXT("TestSleep="), SleepSeconds))
	{
		FPlatformProcess::SleepNoStats(SleepSeconds); // no log line meanwhile, for -NoProgressTimeout and -ExitTimeout
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("TestSpawnChild")))
	{
		// start a copy of this program that sleeps 60 s, print its pid, then sleep; a harness kills this process and
		// checks that the child died with it (agent mode) or survived (-NoAgentChildJob)
		uint32 ChildPid = 0;
		FProcHandle Child = FPlatformProcess::CreateProc(FPlatformProcess::ExecutablePath(), TEXT("-unattended -TestSleep=60 -NoAgentInstanceFile"),
			/*bLaunchDetached*/ false, /*bLaunchHidden*/ true, /*bLaunchReallyHidden*/ true, &ChildPid, 0, nullptr, nullptr);
		UE_LOGF(LogUE59AgentModeTest, Display, "AGENTTEST CHILD %u %ls", ChildPid, Child.IsValid() ? TEXT("started") : TEXT("failed"));
		GLog->Flush();
		FPlatformProcess::SleepNoStats(30.0f);
	}
	float HangSeconds = 0.0f;
	if (FParse::Value(FCommandLine::Get(), TEXT("TestHang="), HangSeconds))
	{
		// 20 frames like the engine loop (OnBeginFrame + game-thread heartbeat), then a game-thread stall that keeps
		// logging (so -NoProgressTimeout does not fire): -HangTimeout=<s> must end it with 126. -TestHangSuspended wraps the
		// stall in SuspendHeartBeat/ResumeHeartBeat, which must keep the check quiet.
		for (int32 Frame = 0; Frame < 20; ++Frame)
		{
			FCoreDelegates::OnBeginFrame.Broadcast();
			FThreadHeartBeat::Get().HeartBeat();
			FPlatformProcess::SleepNoStats(0.05f);
		}
		const bool bSuspended = FParse::Param(FCommandLine::Get(), TEXT("TestHangSuspended"));
		if (bSuspended)
		{
			FThreadHeartBeat::Get().SuspendHeartBeat();
		}
		UE_LOGF(LogUE59AgentModeTest, Display, "AGENTTEST HANG start %.1f s (suspended %d)", HangSeconds, int32(bSuspended));
		const double End = FPlatformTime::Seconds() + HangSeconds;
		while (FPlatformTime::Seconds() < End)
		{
			FPlatformProcess::SleepNoStats(1.0f);
			UE_LOGF(LogUE59AgentModeTest, Display, "AGENTTEST HANG still stalled");
		}
		if (bSuspended)
		{
			FThreadHeartBeat::Get().ResumeHeartBeat();
		}
		UE_LOGF(LogUE59AgentModeTest, Display, "AGENTTEST HANG end");
	}
	FParse::Value(FCommandLine::Get(), TEXT("ReturnCode="), ReturnCode);
	if (ReturnCode != 0)
	{
		UE::RunResult::NoteExitRequest(ReturnCode, TEXT("UE59AgentModeTest -ReturnCode"));
	}
	UE_LOGF(LogUE59AgentModeTest, Display, "AGENTTEST DONE");
	return ReturnCode;
}
