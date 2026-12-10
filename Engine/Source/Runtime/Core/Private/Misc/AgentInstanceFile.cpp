// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AgentInstanceFile.h"

#include "Containers/Map.h"
#include "CoreGlobals.h"
#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AgentMode.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DateTime.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "HAL/PlatformOutputDevices.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"

#include <atomic>

namespace UE::AgentInstance
{
	namespace Private
	{
		struct FState
		{
			FCriticalSection Lock;
			FString Path;
			FString ResultPath;
			FString StartUtc;
			bool bReady = false;
			TMap<FString, uint32> Ports;
			TMap<FString, FString> Fields;
		};

		static FState& State()
		{
			static FState Instance;
			return Instance;
		}

		static std::atomic<bool> GEnabled{false};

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

		static void AppendField(FString& Out, const TCHAR* Key, FStringView Value)
		{
			Out += TEXT(",\n ");
			AppendJsonString(Out, Key);
			Out += TEXT(": ");
			AppendJsonString(Out, Value);
		}

		static FString ProjectPath()
		{
			if (FPaths::IsProjectFilePathSet())
			{
				return FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath());
			}
			// early (before the engine knows the project): the first token when it names a .uproject
			const TCHAR* Stream = FCommandLine::Get();
			FString Token;
			if (FParse::Token(Stream, Token, false) && Token.EndsWith(TEXT(".uproject")))
			{
				return FPaths::ConvertRelativePathToFull(Token.TrimQuotes());
			}
			return FString();
		}

		static const TCHAR* Kind()
		{
			if (IsRunningCommandlet())
			{
				return TEXT("commandlet");
			}
			if (GIsEditor)
			{
				return TEXT("editor");
			}
#if IS_PROGRAM
			return TEXT("program");
#else
			return FApp::IsGame() ? TEXT("game") : TEXT("program");
#endif
		}

		/** Writes the whole file (caller holds the lock). A write to a temporary name and a move keep readers from a half file. */
		static void WriteLocked(FState& S)
		{
			if (!GEnabled.load())
			{
				return; // checked under the lock, so a write that raced Remove() cannot recreate the file
			}
			if (S.Path.IsEmpty())
			{
				const FString Dir = GetDirectory();
				IFileManager::Get().MakeDirectory(*Dir, true);
				S.Path = FPaths::Combine(Dir, FString::Printf(TEXT("%u.json"), FPlatformProcess::GetCurrentProcessId()));
			}
			FString Out = TEXT("{\n \"schema\": 1");
			Out += FString::Printf(TEXT(",\n \"pid\": %u"), FPlatformProcess::GetCurrentProcessId());
			AppendField(Out, TEXT("exe"), FPlatformProcess::ExecutablePath());
			AppendField(Out, TEXT("kind"), Kind());
			AppendField(Out, TEXT("project"), ProjectPath());
			AppendField(Out, TEXT("project_name"), FApp::HasProjectName() ? FApp::GetProjectName() : TEXT(""));
			AppendField(Out, TEXT("engine_dir"), FPaths::ConvertRelativePathToFull(FPaths::EngineDir()));
			AppendField(Out, TEXT("engine_version"), FEngineVersion::Current().ToString());
			AppendField(Out, TEXT("log"), GLog ? FPaths::ConvertRelativePathToFull(FGenericPlatformOutputDevices::GetAbsoluteLogFilename()) : FString());
			AppendField(Out, TEXT("result"), !S.ResultPath.IsEmpty() ? S.ResultPath : FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectLogDir(),
				FString::Printf(TEXT("%s-%u.result.json"), FPlatformProcess::ExecutableName(true), FPlatformProcess::GetCurrentProcessId()))));
			AppendField(Out, TEXT("start_utc"), S.StartUtc);
			Out += FString::Printf(TEXT(",\n \"agent_mode\": %s,\n \"ready\": %s"), UE::AgentMode::IsEnabled() ? TEXT("true") : TEXT("false"), S.bReady ? TEXT("true") : TEXT("false"));
			Out += TEXT(",\n \"ports\": {");
			bool bFirst = true;
			for (const TPair<FString, uint32>& Port : S.Ports)
			{
				Out += bFirst ? TEXT("") : TEXT(", ");
				bFirst = false;
				AppendJsonString(Out, Port.Key);
				Out += FString::Printf(TEXT(": %u"), Port.Value);
			}
			Out += TEXT("}");
			for (const TPair<FString, FString>& Field : S.Fields)
			{
				AppendField(Out, *Field.Key, Field.Value);
			}
			Out += TEXT("\n}\n");
			const FString Temp = S.Path + TEXT(".tmp");
			if (FFileHelper::SaveStringToFile(Out, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			{
				IFileManager::Get().Move(*S.Path, *Temp, /*Replace*/ true, /*EvenIfReadOnly*/ true, /*Attributes*/ false, /*bDoNotRetryOrError*/ true);
			}
		}

		static void Rewrite()
		{
			if (!GEnabled.load())
			{
				return;
			}
			FState& S = State();
			FScopeLock ScopeLock(&S.Lock);
			WriteLocked(S);
		}

		void Initialize(const FString& ResultPath, const TCHAR* CommandLine)
		{
			bool bExpected = false;
			if (!CommandLine || FParse::Param(CommandLine, TEXT("NoAgentInstanceFile")) || !GEnabled.compare_exchange_strong(bExpected, true))
			{
				return;
			}
			FState& S = State();
			{
				FScopeLock ScopeLock(&S.Lock);
				S.ResultPath = ResultPath;
				S.StartUtc = FDateTime::UtcNow().ToIso8601();
			}
			// FCommandLine::Set runs before the file system is up: the first write waits for engine init (editor, game,
			// commandlet), the READY marker (programs) or a reported port, whichever comes first
			FCoreDelegates::GetOnPostEngineInit().AddStatic(&Rewrite);
		}

		void MarkReady()
		{
			if (!GEnabled.load())
			{
				return;
			}
			FState& S = State();
			FScopeLock ScopeLock(&S.Lock);
			S.bReady = true;
			WriteLocked(S);
		}

		void Remove()
		{
			FState& S = State();
			FScopeLock ScopeLock(&S.Lock); // GEnabled changes under the same lock the writers hold
			if (!GEnabled.exchange(false))
			{
				return;
			}
			if (!S.Path.IsEmpty())
			{
				IFileManager::Get().Delete(*S.Path, false, true, true);
			}
		}
	}

	bool IsEnabled()
	{
		return Private::GEnabled.load();
	}

	FString GetDirectory()
	{
		FString Base = FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
		if (Base.IsEmpty())
		{
			Base = FPlatformProcess::UserSettingsDir();
		}
		return FPaths::Combine(Base, TEXT("UnrealEngine"), TEXT("Instances"));
	}

	void SetPort(const TCHAR* Name, uint32 Port)
	{
		if (!IsEnabled() || !Name)
		{
			return;
		}
		Private::FState& S = Private::State();
		FScopeLock ScopeLock(&S.Lock);
		S.Ports.Add(Name, Port);
		Private::WriteLocked(S);
	}

	void SetField(const TCHAR* Name, FStringView Value)
	{
		if (!IsEnabled() || !Name)
		{
			return;
		}
		Private::FState& S = Private::State();
		FScopeLock ScopeLock(&S.Lock);
		S.Fields.Add(Name, FString(Value));
		Private::WriteLocked(S);
	}
}
