// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AgentMode.h"

#include "Containers/StringView.h"
#include "Containers/StringConv.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CString.h"
#include "Misc/Parse.h"
#include "HAL/PlatformTime.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/CoreDelegates.h"
#include "Misc/RunResult.h"
#include "Logging/LogMacros.h"

#include <atomic>
#include <stdio.h>

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace UE::AgentMode
{
	namespace Private
	{
		static std::atomic<bool> GAgentModeEnabled{false};
		static std::atomic<uint32> GAgentSeed{0};
		static std::atomic<bool> GProcessPrepared{false};

		static std::atomic<bool> GInherited{false}; // agent mode inherited from a parent process

		static bool IsRequested(const TCHAR* CommandLine)
		{
			if (FParse::Param(CommandLine, TEXT("NoAgentMode")))
			{
				return false;
			}
			if (FParse::Param(CommandLine, TEXT("AgentMode")))
			{
				return true;
			}
			const FString Env = FPlatformMisc::GetEnvironmentVariable(TEXT("UE_AGENT_MODE"));
			return Env == TEXT("1") || Env.Equals(TEXT("true"), ESearchCase::IgnoreCase);
		}

		/** Agent mode only through the environment a UE agent-mode parent exported (not its own -AgentMode). */
		static bool IsInheritedRequest(const TCHAR* CommandLine)
		{
			if (FParse::Param(CommandLine, TEXT("AgentMode")))
			{
				return false;
			}
			const FString Parent = FPlatformMisc::GetEnvironmentVariable(TEXT("UE_AGENT_MODE_PARENT"));
			return !Parent.IsEmpty() && Parent != FString::FromInt(int32(FPlatformProcess::GetCurrentProcessId()));
		}

		static void AppendSwitch(TCHAR* CommandLine, int32 Capacity, const TCHAR* Switch)
		{
			if (FParse::Param(CommandLine, Switch))
			{
				return;
			}
			const int32 Length = FCString::Strlen(CommandLine);
			const int32 Needed = 2 + FCString::Strlen(Switch); // " -" + name
			if (Length + Needed + 1 > Capacity)
			{
				return; // FCommandLine::Set reports an over-long command line itself
			}
			FCString::StrncatTruncateDest(CommandLine, Capacity, TEXT(" -"));
			FCString::StrncatTruncateDest(CommandLine, Capacity, Switch);
		}

		static void PrepareProcessOnce()
		{
			bool bExpected = false;
			if (!GProcessPrepared.compare_exchange_strong(bExpected, true))
			{
				return;
			}
#if PLATFORM_WINDOWS
			// Inherited by every child process: a crash is an exit code, never a Windows error box
			::SetErrorMode(::GetErrorMode() | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
#endif
			FPlatformMisc::SetEnvironmentVar(TEXT("UE_AGENT_MODE"), TEXT("1"));
			if (!GInherited.load())
			{
				// Children see they inherited agent mode and stay light (UBT, SCW, a launched game, UAT)
				FPlatformMisc::SetEnvironmentVar(TEXT("UE_AGENT_MODE_PARENT"), *FString::FromInt(int32(FPlatformProcess::GetCurrentProcessId())));
			}
		}

		/**
		 * arguments a shell mangled. Git Bash (MSYS) rewrites "/Game/..." into "C:/Program Files/Git/Game/...", turns
		 * "D:\x" into "/d/x" for some tools, and an unquoted Windows path loses its backslashes ("E:Projectsx"). Returns the first
		 * suspicious token's reason, or nullptr. Values after '=' are checked as well as whole tokens.
		 */
		/** JSON string contents (ReplaceCharWithEscapedChar writes \' for an apostrophe, which is not JSON). */
		static FString JsonText(FStringView In)
		{
			FString Out;
			for (const TCHAR C : In)
			{
				if (C == TEXT('"') || C == TEXT('\\'))
				{
					Out.AppendChar(TEXT('\\'));
					Out.AppendChar(C);
				}
				else if (C < 0x20)
				{
					Out += FString::Printf(TEXT("\\u%04x"), int32(C));
				}
				else
				{
					Out.AppendChar(C);
				}
			}
			return Out;
		}

		static const TCHAR* FindMangledArgument(const TCHAR* CommandLine, FString& OutToken)
		{
			const TCHAR* Stream = CommandLine;
			FString Token;
			while (FParse::Token(Stream, Token, false))
			{
				FString Value = Token;
				int32 Equals = INDEX_NONE;
				if (Value.FindChar(TEXT('='), Equals))
				{
					Value.RightChopInline(Equals + 1);
				}
				Value.TrimQuotesInline();
				if (Value.Contains(TEXT("/Program Files/Git/")) || Value.Contains(TEXT("\\Program Files\\Git\\")))
				{
					OutToken = Token;
					return TEXT("Git Bash rewrote a /-prefixed argument into a path under Program Files/Git (quote it, or set MSYS_NO_PATHCONV=1)");
				}
#if PLATFORM_WINDOWS
				if (Value.Len() >= 3 && Value[0] == TEXT('/') && FChar::IsAlpha(Value[1]) && Value[2] == TEXT('/'))
				{
					OutToken = Token;
					return TEXT("a POSIX drive path (/d/...): pass a Windows path (D:/... or D:\\...)");
				}
#endif
				if (Value.Len() >= 3 && FChar::IsAlpha(Value[0]) && Value[1] == TEXT(':') && Value[2] != TEXT('\\') && Value[2] != TEXT('/')
					&& FChar::IsAlnum(Value[2]) && (Equals != INDEX_NONE || Token[0] != TEXT('-')))
				{
					OutToken = Token;
					return TEXT("a drive path without separators (E:Projects...): the shell ate the backslashes; quote the path or use forward slashes");
				}
			}
			return nullptr;
		}

		bool ApplyToCommandLine(TCHAR* CommandLine, int32 Capacity)
		{
			if (!CommandLine || !IsRequested(CommandLine))
			{
				return GAgentModeEnabled.load();
			}
			if (IsInheritedRequest(CommandLine))
			{
				// Inherited: no dialogs, no error boxes; nothing else changes
				GInherited.store(true);
				GAgentModeEnabled.store(true);
				PrepareProcessOnce();
				return true;
			}
			AppendSwitch(CommandLine, Capacity, TEXT("AgentMode"));
			AppendSwitch(CommandLine, Capacity, TEXT("unattended"));
			AppendSwitch(CommandLine, Capacity, TEXT("nosplash"));
			AppendSwitch(CommandLine, Capacity, TEXT("nopause"));
			// machine-readable stdout (JSON lines, every verbosity the file log has); -AgentModeTextStdOut keeps text
			if (!FParse::Param(CommandLine, TEXT("AgentModeTextStdOut")))
			{
				AppendSwitch(CommandLine, Capacity, TEXT("JsonStdOut"));
			}
			AppendSwitch(CommandLine, Capacity, TEXT("FullStdOutLogOutput"));
			if (!FParse::Param(CommandLine, TEXT("nullrhi")))
			{
				AppendSwitch(CommandLine, Capacity, TEXT("RenderOffScreen"));
			}
			GAgentModeEnabled.store(true);
			PrepareProcessOnce();
			// the run's seed, applied after engine init (PreInit seeds from the clock) and logged
			{
				uint32 Seed = 0;
				if (!FParse::Value(CommandLine, TEXT("AgentSeed="), Seed) || Seed == 0)
				{
					Seed = (FPlatformTime::Cycles() & 0x7fffffff) | 1;
				}
				static bool bSeedHooked = false;
				GAgentSeed.store(Seed);
				if (!bSeedHooked)
				{
					bSeedHooked = true;
					FCoreDelegates::GetOnPostEngineInit().AddLambda([]()
					{
						const uint32 S = GAgentSeed.load();
						FMath::RandInit(int32(S));
						FMath::SRandInit(int32(S));
						UE::RunResult::Marker(TEXT("SEED"), FString::FromInt(int32(S)));
					});
				}
			}
			// in agent mode a mangled argument fails at once (exit 1) instead of becoming a silent no-op or a dead run
			FString BadToken;
			if (const TCHAR* Reason = FindMangledArgument(CommandLine, BadToken))
			{
				FPlatformMisc::LocalPrint(*FString::Printf(TEXT("UE_RUN ERROR {\"kind\": \"mangled_argument\", \"argument\": \"%s\", \"reason\": \"%s\"}\n"), *JsonText(BadToken), *JsonText(Reason)));
				fprintf(stderr, "UE_RUN ERROR mangled argument %s: %s\n", TCHAR_TO_UTF8(*BadToken), TCHAR_TO_UTF8(Reason)); // %ls is wrong where TCHAR is char16_t (Wasm)
				fflush(stderr);
				FPlatformMisc::RequestExitWithStatus(true, 1, TEXT("AgentMode: mangled argument"));
			}
			return true;
		}
	}

	bool IsEnabled()
	{
		return Private::GAgentModeEnabled.load();
	}

	bool IsInherited()
	{
		return Private::GInherited.load();
	}

	uint32 GetSeed()
	{
		return IsEnabled() ? Private::GAgentSeed.load() : 0;
	}
}
