// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/RunResult.h"

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/StringView.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformStackWalk.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTLS.h"
#include "HAL/ThreadManager.h"
#include "Logging/LogMacros.h"
#include "Misc/AgentInstanceFile.h"
#include "Misc/AgentMode.h"
#include "Misc/ConfigProvenance.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DateTime.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/OutputDeviceStdOut.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"

#include <atomic>
#include <cstdlib>
#include <stdio.h>
#if !PLATFORM_DESKTOP && (PLATFORM_APPLE || PLATFORM_ANDROID)
#include <unistd.h>
#endif
#if !PLATFORM_DESKTOP && !PLATFORM_APPLE && !PLATFORM_ANDROID && PLATFORM_HAS_CSTDLIB_SIGNAL && __has_include(<csignal>)
#include <csignal>
#define UE_RUNRESULT_DEFAULT_SIGABRT 1
#else
#define UE_RUNRESULT_DEFAULT_SIGABRT 0
#endif

DEFINE_LOG_CATEGORY_STATIC(LogRun, Log, All);

namespace UE::RunResult
{
	namespace Private
	{
		static constexpr int32 MaxFirstErrors = 20;
		static constexpr int32 MaxMessageChars = 400;
		static constexpr int32 MaxRecords = 200;

		struct FMarkerRecord
		{
			FString Kind;
			FString Rest;
			double TMs = 0.0;
		};

		struct FDialogRecord
		{
			FString Caption;
			FString Text;
			FString Answer;
		};

		struct FState
		{
			FCriticalSection Lock;
			FString ResultPath;
			FString MarkerLogPath;
			FString CommandLine;
			FDateTime StartUtc;
			double StartSeconds = 0.0;
			double OriginOffsetMs = 0.0; // ms from -UERunTimeOrigin to StartSeconds
			int32 RequestedExitCode = -1;
			bool bExitRequested = false; // UE59: RequestedExitCode is only meaningful when set (a commandlet may return -1)
			FString RequestedExitCallSite;
			TArray<FMarkerRecord> Markers;
			TArray<FDialogRecord> Dialogs;
			struct FFallbacks { int32 Count = 0; TArray<FString> First; };
			TMap<FString, FFallbacks> Fallbacks; // by kind
		};

		/** Counts errors and warnings by category; keeps the first distinct error messages. */
		class FCountingOutputDevice final : public FOutputDevice
		{
		public:
			FCriticalSection Lock;
			int32 Errors = 0;
			int32 Warnings = 0;
			TMap<FName, int32> ErrorsByCategory;
			TMap<FName, int32> WarningsByCategory;
			TArray<FString> FirstErrors;

			std::atomic<double> LastLineSeconds{0.0};

			virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
			{
				LastLineSeconds.store(FPlatformTime::Seconds(), std::memory_order_relaxed); // progress for -NoProgressTimeout
				const ELogVerbosity::Type Level = ELogVerbosity::Type(Verbosity & ELogVerbosity::VerbosityMask);
				if (Level != ELogVerbosity::Error && Level != ELogVerbosity::Fatal && Level != ELogVerbosity::Warning)
				{
					return;
				}
				FScopeLock ScopeLock(&Lock);
				if (Level == ELogVerbosity::Warning)
				{
					++Warnings;
					++WarningsByCategory.FindOrAdd(Category);
					return;
				}
				++Errors;
				++ErrorsByCategory.FindOrAdd(Category);
				if (FirstErrors.Num() < MaxFirstErrors && V)
				{
					FString Message = FString::Printf(TEXT("%s: %s"), *Category.ToString(), V).Left(MaxMessageChars);
					FirstErrors.AddUnique(MoveTemp(Message));
				}
			}

			virtual bool CanBeUsedOnAnyThread() const override { return true; }
			virtual bool CanBeUsedOnMultipleThreads() const override { return true; }
		};

		// Leaked on purpose: the watchdog thread is never joined and the counter stays in GLog during static destruction
		static FState& State()
		{
			static FState* Instance = new FState();
			return *Instance;
		}

		static FCountingOutputDevice& Counter()
		{
			static FCountingOutputDevice* Instance = new FCountingOutputDevice();
			return *Instance;
		}

		static void WriteFile(int32 ExitCode, const TCHAR* Reason, bool bAllowLocking);
		static std::atomic<bool>& GFinalWrittenFlag();

		// hang check state: the game thread's last heartbeat, whether a frame has run, and the suspend count.
		static std::atomic<double> GLastGameBeatSeconds{0.0};
		static std::atomic<bool> GFrameSeen{false};
		static std::atomic<int32> GHangSuspendCount{0};

		/** All registered threads' stacks into the log (the game thread first), for the hang exit. */
		static void DumpAllThreadStacks(const TCHAR* Why)
		{
			TArray<TPair<uint32, FString>> Threads;
			if (GGameThreadId != 0)
			{
				Threads.Emplace(GGameThreadId, TEXT("GameThread"));
			}
			FThreadManager::Get().ForEachThread([&Threads](uint32 ThreadId, FRunnableThread* Thread)
			{
				if (ThreadId != GGameThreadId && ThreadId != FPlatformTLS::GetCurrentThreadId() && Threads.Num() < 256)
				{
					Threads.Emplace(ThreadId, Thread ? Thread->GetThreadName() : FString());
				}
			});
			const SIZE_T StackSize = 65536;
			ANSICHAR* Stack = static_cast<ANSICHAR*>(FMemory::SystemMalloc(StackSize));
			if (!Stack)
			{
				return;
			}
			for (const TPair<uint32, FString>& Thread : Threads)
			{
				Stack[0] = 0;
				FPlatformStackWalk::ThreadStackWalkAndDump(Stack, StackSize, 0, Thread.Key);
				UE_LOGF(LogRun, Error, "watchdog (%ls): thread %u %ls stack:\n%hs", Why, Thread.Key, *Thread.Value, Stack);
			}
			FMemory::SystemFree(Stack);
		}

		/**
		 * The watchdog's forced exit runs ApplicationWillTerminate and flushes GLog on its thread; with a hung game thread
		 * holding a lock that can block for good, so this second thread ends the process hard once it has logged nothing for
		 * 10 s (a shutdown that still makes progress, such as a DDC flush or the result write, is not cut off half way), and at
		 * the latest 120 s after the watchdog fired. Desktop C libraries end the process with the exit code (_Exit); _Exit is
		 * not declared by every platform's C library, so Apple and Android use POSIX _exit and the rest abort with the default
		 * SIGABRT action (the result file already holds the code).
		 */
		class FHardExitThread final : public FRunnable
		{
		public:
			explicit FHardExitThread(int32 InExitCode) : ExitCode(InExitCode) {}

			virtual uint32 Run() override
			{
				const double FiredSeconds = FPlatformTime::Seconds();
				for (;;)
				{
					FPlatformProcess::SleepNoStats(1.0f);
					const double NowSeconds = FPlatformTime::Seconds();
					const double LastLineSeconds = FMath::Max(Counter().LastLineSeconds.load(std::memory_order_relaxed), FiredSeconds);
					if (NowSeconds - LastLineSeconds >= 10.0 || NowSeconds - FiredSeconds >= 120.0)
					{
						break;
					}
				}
				fprintf(stderr, "UE_RUN ERROR {\"kind\": \"hard_exit\", \"exit_code\": %d}\n", ExitCode);
				fflush(stderr);
#if PLATFORM_DESKTOP
				_Exit(ExitCode);
#elif PLATFORM_APPLE || PLATFORM_ANDROID
				_exit(ExitCode); // POSIX: no handlers, no atexit, keeps the exit code
#else
				// where the C library has signals, the engine's SIGABRT crash handler would call GLog->Panic, which can block on
				// the log this thread is escaping
#if UE_RUNRESULT_DEFAULT_SIGABRT
				std::signal(SIGABRT, SIG_DFL);
#endif
				std::abort();
#endif
			}

		private:
			int32 ExitCode = 0;
		};

		/**
		 * -ExitTimeout=<s> (hard limit), -NoProgressTimeout=<s> (no log line for that long) and -HangTimeout=<s> (the
		 * game thread, once it has run a frame, sends no heartbeat for that long). On a trigger: stacks into the log (the game
		 * thread's; every thread's for a hang), UE_RUN ERROR, the result file with 124, 125 or 126, and a forced exit with that code.
		 */
		class FWatchdog final : public FRunnable
		{
		public:
			double ExitTimeout = 0.0;
			double NoProgressTimeout = 0.0;
			double HangTimeout = 0.0;
			double StartSeconds = 0.0;
			std::atomic<bool> bStop{false};

			virtual uint32 Run() override
			{
				while (!bStop.load())
				{
					FPlatformProcess::SleepNoStats(0.5f);
					if (bStop.load() || GFinalWrittenFlag().load())
					{
						return 0; // the process is exiting; its final result is written
					}
					const double Now = FPlatformTime::Seconds();
					int32 Code = 0;
					const TCHAR* Why = nullptr;
					if (ExitTimeout > 0.0 && Now - StartSeconds > ExitTimeout)
					{
						Code = int32(EExitCode::Timeout);
						Why = TEXT("timeout");
					}
					const double Last = FMath::Max(Counter().LastLineSeconds.load(std::memory_order_relaxed), StartSeconds);
					if (!Why && NoProgressTimeout > 0.0 && Now - Last > NoProgressTimeout)
					{
						Code = int32(EExitCode::NoProgress);
						Why = TEXT("no_progress");
					}
					double StalledSeconds = 0.0;
					if (!Why && HangTimeout > 0.0 && GFrameSeen.load(std::memory_order_relaxed)
						&& GHangSuspendCount.load(std::memory_order_relaxed) <= 0 && !FPlatformMisc::IsDebuggerPresent())
					{
						StalledSeconds = Now - GLastGameBeatSeconds.load(std::memory_order_relaxed);
						if (StalledSeconds > HangTimeout)
						{
							Code = int32(EExitCode::Hang);
							Why = TEXT("hang");
						}
					}
					if (Why)
					{
						// on the log (stdout, the file) and the marker log; LocalPrint alone reached only a debugger
						Marker(TEXT("ERROR"), FString::Printf(TEXT("{\"kind\": \"%s\", \"after_s\": %.1f, \"game_thread_stalled_s\": %.1f}"), Why, Now - StartSeconds, StalledSeconds));
						UE_LOGF(LogRun, Error, "watchdog: %ls after %.1f s (game thread without a heartbeat for %.1f s)", Why, Now - StartSeconds, StalledSeconds);
						FDebug::DumpStackTraceToLog(TEXT("watchdog: stack of the watchdog thread"), ELogVerbosity::Error);
						if (Code == int32(EExitCode::Hang))
						{
							DumpAllThreadStacks(Why);
						}
						else if (GGameThreadId != 0)
						{
							const SIZE_T StackSize = 65536;
							ANSICHAR* Stack = static_cast<ANSICHAR*>(FMemory::SystemMalloc(StackSize));
							if (Stack)
							{
								Stack[0] = 0;
								FPlatformStackWalk::ThreadStackWalkAndDump(Stack, StackSize, 0, GGameThreadId);
								UE_LOGF(LogRun, Error, "watchdog (%ls): game thread stack:\n%hs", Why, Stack);
								FMemory::SystemFree(Stack);
							}
						}
						if (GLog)
						{
							GLog->Flush();
						}
						WriteFile(Code, Why, true);
						GFinalWrittenByWatchdog.store(true);
						// leaked: the process ends (see FHardExitThread)
						FRunnableThread::Create(new FHardExitThread(Code), TEXT("UE59RunHardExit"), 16 * 1024, TPri_Highest);
						FPlatformMisc::RequestExitWithStatus(true, uint8(Code), TEXT("watchdog"));
						return 0;
					}
				}
				return 0;
			}

			static std::atomic<bool> GFinalWrittenByWatchdog;
		};
		std::atomic<bool> FWatchdog::GFinalWrittenByWatchdog{false};
		static FWatchdog* GWatchdog = nullptr; // stopped at exit

		static std::atomic<bool> GEnabled{false};
		static std::atomic<bool> GFinalWritten{false};
		static std::atomic<bool>& GFinalWrittenFlag() { return GFinalWritten; }

		// The crash record's path and text, formatted at set-up so the crash path needs no allocation
		static ANSICHAR GCrashRecordPath[1024] = {};
		static const char GCrashRecord[] = "{\n \"schema\": 1,\n \"kind\": \"ue_process_result\",\n \"exit_code\": 3,\n \"reason\": \"fatal_or_crash\",\n \"partial\": true\n}\n";
		static void WriteCrashRecordNoAlloc()
		{
			if (GCrashRecordPath[0])
			{
				FILE* F = nullptr;
#if PLATFORM_MICROSOFT // fopen is deprecated (C4996) in every Microsoft CRT, not only on Windows
				if (fopen_s(&F, GCrashRecordPath, "wb") != 0)
				{
					F = nullptr;
				}
#else
				F = fopen(GCrashRecordPath, "wb");
#endif
				if (F)
				{
					fwrite(GCrashRecord, 1, sizeof(GCrashRecord) - 1, F);
					fclose(F);
				}
			}
		}

		static double NowMs()
		{
			FState& S = State();
			return (FPlatformTime::Seconds() - S.StartSeconds) * 1000.0 + S.OriginOffsetMs;
		}

		/** Strict JSON string (no NaN anywhere: numbers are written by the callers as integers or finite doubles). */
		static void AppendJsonString(FString& Out, FStringView Text)
		{
			Out.AppendChar(TEXT('"'));
			for (const TCHAR C : Text)
			{
				switch (C)
				{
				case TEXT('"'): Out += TEXT("\\\""); break;
				case TEXT('\\'): Out += TEXT("\\\\"); break;
				case TEXT('\n'): Out += TEXT("\\n"); break;
				case TEXT('\r'): Out += TEXT("\\r"); break;
				case TEXT('\t'): Out += TEXT("\\t"); break;
				default:
					if (C < 0x20)
					{
						Out += FString::Printf(TEXT("\\u%04x"), int32(C));
					}
					else
					{
						Out.AppendChar(C);
					}
				}
			}
			Out.AppendChar(TEXT('"'));
		}

		static void AppendKey(FString& Out, const TCHAR* Key, bool& bFirst)
		{
			Out += bFirst ? TEXT("\n ") : TEXT(",\n ");
			bFirst = false;
			AppendJsonString(Out, Key);
			Out += TEXT(": ");
		}

		static FString FiniteNumber(double Value)
		{
			return FMath::IsFinite(Value) ? FString::Printf(TEXT("%.1f"), Value) : FString(TEXT("null"));
		}

		static FString BuildJson(int32 ExitCode, const TCHAR* Reason, bool bWithLists)
		{
			FState& S = State();
			FString Out = TEXT("{");
			bool bFirst = true;
			AppendKey(Out, TEXT("schema"), bFirst); Out += TEXT("1");
			AppendKey(Out, TEXT("kind"), bFirst); AppendJsonString(Out, TEXT("ue_process_result"));
			AppendKey(Out, TEXT("exit_code"), bFirst); Out += FString::FromInt(ExitCode);
			AppendKey(Out, TEXT("reason"), bFirst); AppendJsonString(Out, Reason ? Reason : TEXT(""));
			AppendKey(Out, TEXT("agent_mode"), bFirst); Out += UE::AgentMode::IsEnabled() ? TEXT("true") : TEXT("false");
			AppendKey(Out, TEXT("exe"), bFirst); AppendJsonString(Out, FPlatformProcess::ExecutableName(false));
			AppendKey(Out, TEXT("pid"), bFirst); Out += FString::FromInt(int32(FPlatformProcess::GetCurrentProcessId()));
			AppendKey(Out, TEXT("command_line"), bFirst); AppendJsonString(Out, FCommandLine::IsInitialized() ? FString(FCommandLine::GetForLogging()) : FString()); // the logged form, never the raw line
			AppendKey(Out, TEXT("build"), bFirst);
			{
				Out += TEXT("{\"branch\": ");
				AppendJsonString(Out, FApp::GetBranchName());
				Out += FString::Printf(TEXT(", \"changelist\": %u, \"configuration\": "), FEngineVersion::Current().GetChangelist());
				AppendJsonString(Out, LexToString(FApp::GetBuildConfiguration()));
				Out += TEXT("}");
			}
			AppendKey(Out, TEXT("started_utc"), bFirst); AppendJsonString(Out, S.StartUtc.ToIso8601());
			AppendKey(Out, TEXT("ended_utc"), bFirst); AppendJsonString(Out, FDateTime::UtcNow().ToIso8601());
			AppendKey(Out, TEXT("duration_s"), bFirst); Out += FiniteNumber(FPlatformTime::Seconds() - S.StartSeconds);
			AppendKey(Out, TEXT("exit_request"), bFirst);
			if (S.bExitRequested)
			{
				Out += FString::Printf(TEXT("{\"code\": %d, \"call_site\": "), S.RequestedExitCode);
				AppendJsonString(Out, S.RequestedExitCallSite);
				Out += TEXT("}");
			}
			else
			{
				Out += TEXT("null");
			}
			AppendKey(Out, TEXT("fatal_message"), bFirst);
			if (GIsCriticalError && GErrorHist[0])
			{
				AppendJsonString(Out, FStringView(GErrorHist).Left(4000));
			}
			else
			{
				Out += TEXT("null");
			}
			if (bWithLists)
			{
				FCountingOutputDevice& C = Counter();
				FScopeLock CounterLock(&C.Lock);
				AppendKey(Out, TEXT("log"), bFirst);
				Out += FString::Printf(TEXT("{\"errors\": %d, \"warnings\": %d, \"errors_by_category\": {"), C.Errors, C.Warnings);
				bool bFirstCategory = true;
				for (const TPair<FName, int32>& Pair : C.ErrorsByCategory)
				{
					Out += bFirstCategory ? TEXT("") : TEXT(", ");
					bFirstCategory = false;
					AppendJsonString(Out, Pair.Key.ToString());
					Out += FString::Printf(TEXT(": %d"), Pair.Value);
				}
				Out += TEXT("}, \"warnings_by_category\": {");
				bFirstCategory = true;
				for (const TPair<FName, int32>& Pair : C.WarningsByCategory)
				{
					Out += bFirstCategory ? TEXT("") : TEXT(", ");
					bFirstCategory = false;
					AppendJsonString(Out, Pair.Key.ToString());
					Out += FString::Printf(TEXT(": %d"), Pair.Value);
				}
				Out += TEXT("}, \"first_errors\": [");
				for (int32 Index = 0; Index < C.FirstErrors.Num(); ++Index)
				{
					Out += Index ? TEXT(", ") : TEXT("");
					AppendJsonString(Out, C.FirstErrors[Index]);
				}
				Out += TEXT("]}");

				AppendKey(Out, TEXT("suppressed_dialogs"), bFirst);
				Out += TEXT("[");
				for (int32 Index = 0; Index < S.Dialogs.Num(); ++Index)
				{
					const FDialogRecord& D = S.Dialogs[Index];
					Out += Index ? TEXT(", {\"caption\": ") : TEXT("{\"caption\": ");
					AppendJsonString(Out, D.Caption);
					Out += TEXT(", \"text\": ");
					AppendJsonString(Out, D.Text);
					Out += TEXT(", \"answer\": ");
					AppendJsonString(Out, D.Answer);
					Out += TEXT("}");
				}
				Out += TEXT("]");

				AppendKey(Out, TEXT("fallbacks"), bFirst);
				Out += TEXT("{");
				{
					bool bFirstKind = true;
					for (const TPair<FString, FState::FFallbacks>& F : S.Fallbacks)
					{
						Out += bFirstKind ? TEXT("") : TEXT(", ");
						bFirstKind = false;
						AppendJsonString(Out, F.Key);
						Out += FString::Printf(TEXT(": {\"count\": %d, \"first\": ["), F.Value.Count);
						for (int32 Index = 0; Index < F.Value.First.Num(); ++Index)
						{
							Out += Index ? TEXT(", ") : TEXT("");
							AppendJsonString(Out, F.Value.First[Index]);
						}
						Out += TEXT("]}");
					}
				}
				Out += TEXT("}");

				AppendKey(Out, TEXT("markers"), bFirst);
				Out += TEXT("[");
				for (int32 Index = 0; Index < S.Markers.Num(); ++Index)
				{
					const FMarkerRecord& M = S.Markers[Index];
					Out += Index ? TEXT(", {\"kind\": ") : TEXT("{\"kind\": ");
					AppendJsonString(Out, M.Kind);
					Out += TEXT(", \"rest\": ");
					AppendJsonString(Out, M.Rest);
					Out += TEXT(", \"t_ms\": ") + FiniteNumber(M.TMs) + TEXT("}");
				}
				Out += TEXT("]");
			}
			Out += TEXT("\n}\n");
			return Out;
		}

		static FString DefaultResultPath()
		{
			return FPaths::Combine(FPaths::ProjectLogDir(), FString::Printf(TEXT("%s-%u.result.json"),
				FPlatformProcess::ExecutableName(true), FPlatformProcess::GetCurrentProcessId()));
		}

		static void ArmCrashRecord(const FString& Path)
		{
			FCStringAnsi::Strncpy(GCrashRecordPath, TCHAR_TO_UTF8(*FPaths::ConvertRelativePathToFull(Path)), UE_ARRAY_COUNT(GCrashRecordPath)); // set up ahead of any crash
		}

		void NoteLogDirectoryReady()
		{
			if (!GEnabled.load())
			{
				return;
			}
			const FState& S = State();
			ArmCrashRecord(S.ResultPath.IsEmpty() ? DefaultResultPath() : S.ResultPath);
		}

		static void WriteFile(int32 ExitCode, const TCHAR* Reason, bool bAllowLocking)
		{
			FState& S = State();
			const FString Path = S.ResultPath.IsEmpty() ? DefaultResultPath() : S.ResultPath;
			FString Json;
			if (bAllowLocking && S.Lock.TryLock())
			{
				Json = BuildJson(ExitCode, Reason, true);
				S.Lock.Unlock();
			}
			else
			{
				Json = BuildJson(ExitCode, Reason, false); // the crash path, or another thread holds the state: no lists
			}
			FFileHelper::SaveStringToFile(Json, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}

		void Initialize(const TCHAR* CommandLine)
		{
			if (GEnabled.load() || !CommandLine)
			{
				return;
			}
#if UE_BUILD_SHIPPING
			// Security policy: a shipped game takes no caller-chosen output path, so a launch argument that reaches it cannot
			// write a file. The result, when agent mode or -UERunHarness asks for one, goes to its default path under Saved/Logs.
			FString IgnoredPath;
			if (FParse::Value(CommandLine, TEXT("ResultFile="), IgnoredPath) || FParse::Value(CommandLine, TEXT("JsonLog="), IgnoredPath)
				|| FParse::Value(CommandLine, TEXT("UERunMarkerLog="), IgnoredPath))
			{
				UE_LOGF(LogRun, Warning, "Shipping builds ignore -ResultFile=, -JsonLog= and -UERunMarkerLog=.");
			}
			const FString ResultPath;
#else
			// -JsonLog=<path> writes the stdout JSON records into a file beside the text log (with or without a result)
			static std::atomic<bool> GJsonLogAdded{false};
			FString JsonLogPath;
			if (GLog && FParse::Value(CommandLine, TEXT("JsonLog="), JsonLogPath) && !JsonLogPath.IsEmpty() && !GJsonLogAdded.exchange(true))
			{
				JsonLogPath = FPaths::ConvertRelativePathToFull(JsonLogPath);
				IFileManager::Get().MakeDirectory(*FPaths::GetPath(JsonLogPath), true);
				// never deleted: the redirector may log during static destruction, after a static device would be gone
				GLog->AddOutputDevice(new FOutputDeviceStdOutput(*JsonLogPath));
			}
			FString ResultPath;
			FParse::Value(CommandLine, TEXT("ResultFile="), ResultPath);
#endif
			// An inherited agent mode (a child of an agent-mode process) gets no result of its own unless asked
			const bool bRequested = (UE::AgentMode::IsEnabled() && !UE::AgentMode::IsInherited()) || FParse::Param(CommandLine, TEXT("UERunHarness")) || !ResultPath.IsEmpty();
			if (!bRequested)
			{
				return;
			}
			bool bExpected = false;
			if (!GEnabled.compare_exchange_strong(bExpected, true))
			{
				return;
			}
			FState& S = State();
			S.ResultPath = ResultPath;
			// This runs inside FCommandLine::Set, before the command line counts as initialized, so nothing here may resolve
			// a path through FPaths (ProjectLogDir reads the command line and fatals that early, and FPaths caches the saved
			// folder on first use, before the project is known). An explicit -ResultFile= is armed as given; the default path
			// is armed by NoteLogDirectoryReady (FEngineLoop, once the log folder is final), and at PostEngineInit for hosts
			// that do not run FEngineLoop's AppInit.
			if (!ResultPath.IsEmpty())
			{
				FCStringAnsi::Strncpy(GCrashRecordPath, TCHAR_TO_UTF8(*ResultPath), UE_ARRAY_COUNT(GCrashRecordPath)); // set up ahead of any crash
			}
			FCoreDelegates::GetOnPostEngineInit().AddStatic([]()
			{
				NoteLogDirectoryReady();
			});
#if !UE_BUILD_SHIPPING
			FParse::Value(CommandLine, TEXT("UERunMarkerLog="), S.MarkerLogPath);
#endif
			S.CommandLine.Reset(); // never the raw line (FCommandLine::GetForLogging() is read when the file is written)
			S.StartUtc = FDateTime::UtcNow();
			S.StartSeconds = FPlatformTime::Seconds();
			UE::AgentInstance::Private::Initialize(ResultPath, CommandLine); // the instance registry file
			UE::ConfigProvenance::Private::Initialize(); // UE_RUN CONFIG after engine init
			int64 OriginEpochMs = 0;
			if (FParse::Value(CommandLine, TEXT("UERunTimeOrigin="), OriginEpochMs) && OriginEpochMs > 0)
			{
				const int64 NowEpochMs = (S.StartUtc - FDateTime(1970, 1, 1)).GetTicks() / ETimespan::TicksPerMillisecond;
				S.OriginOffsetMs = double(NowEpochMs - OriginEpochMs);
			}
			if (GLog)
			{
				GLog->AddOutputDevice(&Counter());
			}
			double ExitTimeout = 0.0, NoProgressTimeout = 0.0, HangTimeout = 0.0;
			FParse::Value(CommandLine, TEXT("ExitTimeout="), ExitTimeout);
			FParse::Value(CommandLine, TEXT("NoProgressTimeout="), NoProgressTimeout);
			if (!FParse::Value(CommandLine, TEXT("HangTimeout="), HangTimeout) && UE::AgentMode::IsEnabled() && !UE::AgentMode::IsInherited())
			{
				// agent mode default; the check arms only once the engine loop runs a frame: 900 s in the editor (World
				// Partition loads, DDC builds and PIE starts can block without heartbeats), 300 s elsewhere
				HangTimeout = FParse::Param(CommandLine, TEXT("game")) || !FCString::Stristr(FPlatformProcess::ExecutableName(false), TEXT("Editor")) ? 300.0 : 900.0;
			}
			if (HangTimeout > 0.0)
			{
				FCoreDelegates::OnBeginFrame.AddStatic([]()
				{
					NoteGameThreadHeartBeat();
					GFrameSeen.store(true, std::memory_order_relaxed);
				});
			}
			if (ExitTimeout > 0.0 || NoProgressTimeout > 0.0 || HangTimeout > 0.0)
			{
				FWatchdog* Watchdog = new FWatchdog(); // leaked on purpose; the thread is never joined
				Watchdog->ExitTimeout = ExitTimeout;
				Watchdog->NoProgressTimeout = NoProgressTimeout;
				Watchdog->HangTimeout = HangTimeout;
				Watchdog->StartSeconds = S.StartSeconds;
				GWatchdog = Watchdog;
				FRunnableThread::Create(Watchdog, TEXT("UE59RunWatchdog"), 64 * 1024, TPri_AboveNormal);
			}
			FCoreDelegates::OnExit.AddStatic([]()
			{
				if (GWatchdog)
				{
					GWatchdog->bStop.store(true); // no timeout may rewrite the final result or kill the exiting process
				}
				const FState& St = State();
				// A critical error wins over a recorded exit code of 0
				// UE59: a requested negative code (a commandlet's -1) is a failure: exit_code 1 (error), the code itself in exit_request
				const bool bRequested = St.bExitRequested;
				const int32 Code = GIsCriticalError ? (bRequested && St.RequestedExitCode > 0 ? St.RequestedExitCode : int32(EExitCode::FatalOrCrash))
					: (!bRequested ? int32(EExitCode::Ok) : (St.RequestedExitCode >= 0 ? St.RequestedExitCode : int32(EExitCode::Error)));
				const TCHAR* Why = GIsCriticalError ? TEXT("fatal") : (bRequested && St.RequestedExitCode != 0 ? TEXT("exit_request") : TEXT("ok"));
				{
					// one summary line per fallback kind
					FState& Fs = State();
					FScopeLock FallbackLock(&Fs.Lock);
					for (const TPair<FString, FState::FFallbacks>& F : Fs.Fallbacks)
					{
						UE_LOGF(LogRun, Warning, "Fallbacks this run: %d x %ls (first: %ls)", F.Value.Count, *F.Key, F.Value.First.Num() ? *F.Value.First[0] : TEXT(""));
					}
				}
				Marker(TEXT("DONE"), FString::FromInt(Code));
				GFinalWritten.store(true); // before the write, so a watchdog tick cannot slip in after it
				WriteFile(Code, Why, true);
				UE::AgentInstance::Private::Remove();
			});
			FCoreDelegates::OnHandleSystemError.AddStatic([]()
			{
				// a check(), a fatal log or a crash: the process is going down with exit code 3
				if (GWatchdog)
				{
					GWatchdog->bStop.store(true);
				}
				GFinalWritten.store(true);
				WriteCrashRecordNoAlloc(); // survives a crash inside the allocator
				WriteFile(int32(EExitCode::FatalOrCrash), TEXT("fatal_or_crash"), false);
			});
		}
	}

	bool IsEnabled()
	{
		return Private::GEnabled.load();
	}

	void NoteGameThreadHeartBeat()
	{
		Private::GLastGameBeatSeconds.store(FPlatformTime::Seconds(), std::memory_order_relaxed);
	}

	void SuspendHangCheck()
	{
		Private::GHangSuspendCount.fetch_add(1, std::memory_order_relaxed);
	}

	void ResumeHangCheck()
	{
		NoteGameThreadHeartBeat(); // the resumed stretch starts now
		// Floor at 0 (stock code tolerates an unmatched ResumeHeartBeat)
		int32 Count = Private::GHangSuspendCount.load(std::memory_order_relaxed);
		while (Count > 0 && !Private::GHangSuspendCount.compare_exchange_weak(Count, Count - 1, std::memory_order_relaxed))
		{
		}
	}

	void Marker(const TCHAR* Kind, FStringView Rest)
	{
		if (!IsEnabled() || !Kind)
		{
			return;
		}
		Private::FState& S = Private::State();
		const double TMs = Private::NowMs();
		const FString RestString(Rest);
		const FString Line = RestString.IsEmpty()
			? FString::Printf(TEXT("UE_RUN %s t=%.0f"), Kind, TMs)
			: FString::Printf(TEXT("UE_RUN %s %s t=%.0f"), Kind, *RestString, TMs);
		FString MarkerLogPath;
		{
			FScopeLock ScopeLock(&S.Lock);
			if (S.Markers.Num() < Private::MaxRecords)
			{
				S.Markers.Add({FString(Kind), RestString, TMs});
			}
			MarkerLogPath = S.MarkerLogPath;
		}
		UE_LOGF(LogRun, Display, "%ls", *Line);
		if (FCString::Strcmp(Kind, TEXT("READY")) == 0)
		{
			UE::AgentInstance::Private::MarkReady();
		}
		if (!MarkerLogPath.IsEmpty())
		{
			FFileHelper::SaveStringToFile(Line + TEXT("\n"), *MarkerLogPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
				&IFileManager::Get(), FILEWRITE_Append);
		}
	}

	void NoteExitRequest(int32 ReturnCode, const TCHAR* CallSite)
	{
		if (!IsEnabled())
		{
			return;
		}
		Private::FState& S = Private::State();
		FScopeLock ScopeLock(&S.Lock);
		S.RequestedExitCode = ReturnCode;
		S.bExitRequested = true;
		S.RequestedExitCallSite = CallSite ? CallSite : TEXT("");
	}

	void NoteFallback(const TCHAR* Kind, FStringView Subject, FStringView Reason)
	{
		if (!IsEnabled() || !Kind)
		{
			return;
		}
		Private::FState& S = Private::State();
		bool bLog = false;
		FString Entry = FString(Subject).Left(Private::MaxMessageChars);
		if (!Reason.IsEmpty())
		{
			Entry += TEXT(": ");
			Entry += FString(Reason).Left(Private::MaxMessageChars);
		}
		{
			FScopeLock ScopeLock(&S.Lock);
			Private::FState::FFallbacks& F = S.Fallbacks.FindOrAdd(Kind);
			++F.Count;
			if (F.First.Num() < 20)
			{
				F.First.Add(Entry);
				bLog = UE::AgentMode::IsEnabled();
			}
		}
		if (bLog)
		{
			UE_LOGF(LogRun, Warning, "Fallback %ls: %ls", Kind, *Entry);
		}
	}

	void NoteSuppressedDialog(const TCHAR* Caption, const TCHAR* Text, const TCHAR* Answer)
	{
		if (!IsEnabled())
		{
			return;
		}
		Private::FState& S = Private::State();
		FScopeLock ScopeLock(&S.Lock);
		if (S.Dialogs.Num() < Private::MaxRecords)
		{
			S.Dialogs.Add({FString(Caption ? Caption : TEXT("")), FString(Text ? Text : TEXT("")).Left(Private::MaxMessageChars),
				FString(Answer ? Answer : TEXT(""))});
		}
	}

	void Write(int32 ExitCode, const TCHAR* Reason)
	{
		// the watchdog's own forced exit must not overwrite its timeout/no_progress result
		if (IsEnabled() && !Private::FWatchdog::GFinalWrittenByWatchdog.load())
		{
			Private::WriteFile(ExitCode, Reason, true);
		}
	}
}
