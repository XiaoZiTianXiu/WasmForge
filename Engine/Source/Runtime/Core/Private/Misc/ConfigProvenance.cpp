// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// UE 5.9: effective configuration and command-line provenance for agent runs.
//  - After engine init, a run with a result (agent mode, -UERunHarness, -ResultFile=) prints one
//    `UE_RUN CONFIG {...}` marker: build configuration, the command line, the frame limiter and vsync cvars, and every
//    console variable whose value differs from its default with the value, the default and who set it (SetBy).
//  - A build warns loudly when one of a short list of command-line options (-ini:, -ExecCmds, the -dpcvars tags, -cvarsini)
//    is on the command line and the build compiles out that option's main parser, under each parse site's own condition:
//    Shipping builds of non-Server targets (Game and Client) that are not PGO-profiling builds compile out the main parser
//    of each of them (a Shipping build of a Server target keeps -ini:, a PGO-profiling build keeps -ExecCmds; other code
//    may still read -ExecCmds and the -dpcvars tags, see the -ExecCmds entry below); Test applies them unless its target turns cheat cvars off in Test (then it drops -cvarsini).
//    Other options the same guards drop (EXEC=, -vsync, -novsync, -iniFile=, -CustomConfig=) are not checked.
//  - The console command `Config.Explain <cvar>` prints a variable's value, default, set-by and flags (any build with
//    console commands).

#include "Misc/ConfigProvenance.h"

#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "HAL/IConsoleManager.h"
#include "Logging/LogMacros.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Parse.h"
#include "Misc/RunResult.h"

#include <atomic>

DEFINE_LOG_CATEGORY_STATIC(LogConfigProvenance, Log, All);

namespace UE::ConfigProvenance
{
	namespace Private
	{
		static constexpr int32 MaxCVars = 400;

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

		static FString SetByName(const IConsoleVariable* Var)
		{
			return GetConsoleVariableSetByName(EConsoleVariableFlags(Var->GetFlags() & ECVF_SetByMask));
		}

		static void AppendCVar(FString& Out, const TCHAR* Name, IConsoleVariable* Var)
		{
			Out += TEXT("{\"name\": ");
			AppendJsonString(Out, Name);
			Out += TEXT(", \"value\": ");
			AppendJsonString(Out, Var->GetString());
			Out += TEXT(", \"default\": ");
			AppendJsonString(Out, Var->GetDefaultValue());
			Out += TEXT(", \"set_by\": ");
			AppendJsonString(Out, SetByName(Var));
			Out += TEXT("}");
		}

		// How an option's main parser finds it on the command line.
		enum class EIgnoredMatch : uint8
		{
			Value,			// FParse::Value finds the key
			NonEmptyValue,	// FParse::Value finds the key and its value is not empty
			IniSwitch,		// an -ini:<File>: switch, found as HasIniSwitch finds it
		};

		// One checked option: its name in the message and the marker, the key it is matched by (its main parser's key, except
		// for -ExecCmds, see that entry), and how that parser looks for it.
		struct FIgnoredOption
		{
			const TCHAR* Name;
			const TCHAR* Key;
			EIgnoredMatch Match;
		};

		// True when the command line holds an -ini:<File>: switch the way FConfigFile::OverrideFromCommandline finds one for a
		// file: a token (FParse::Token without escapes, as that function walks the command line) that starts with
		// -ini:<File>: ignoring case, where -ini:<File>: is also found outside double quotes (FCString::Strifind skipping
		// quoted text, that function's early-out). No config file has an empty name, so <File> is not empty; which config files
		// load is not known here, so any other <File> counts.
		static bool HasIniSwitch(const TCHAR* CommandLine)
		{
			static constexpr int32 PrefixLen = UE_ARRAY_COUNT(TEXT("-ini:")) - 1;
			FString Token;
			for (const TCHAR* Stream = CommandLine; FParse::Token(Stream, Token, /*bUseEscape*/ false);)
			{
				const int32 FileEnd = Token.StartsWith(TEXT("-ini:")) ? Token.Find(TEXT(":"), ESearchCase::CaseSensitive, ESearchDir::FromStart, PrefixLen) : INDEX_NONE;
				if (FileEnd > PrefixLen && FCString::Strifind(CommandLine, *Token.Left(FileEnd + 1), /*bSkipQuotedChars*/ true) != nullptr)
				{
					return true;
				}
			}
			return false;
		}

		// Warns when one of the options listed here is on the command line and this build compiles out its main parser, each
		// under the condition of the parse site named above it and matched the way that parser matches it (-ExecCmds only in
		// its dashed form, see that entry). Other options the
		// same guards drop (EXEC=, -vsync, -novsync, -iniFile=, -CustomConfig=) are not checked.
		static void WarnIgnoredSwitches()
		{
			static const FIgnoredOption Ignored[] =
			{
#if !ALLOW_INI_OVERRIDE_FROM_COMMANDLINE
				// ConfigCacheIni.cpp, FConfigFile::OverrideFromCommandline: #if ALLOW_INI_OVERRIDE_FROM_COMMANDLINE
				// (UE_SERVER || !UE_BUILD_SHIPPING); it finds -ini:<File>: as HasIniSwitch does
				{ TEXT("-ini:"), TEXT("-ini:"), EIgnoredMatch::IniSwitch },
#endif
#if UE_BUILD_SHIPPING && !ENABLE_PGO_PROFILE
				// UnrealEngine.cpp, UEngine::Init: #if !(UE_BUILD_SHIPPING) || ENABLE_PGO_PROFILE; its
				// ParseExecCmdsFromCommandLine reads ExecCmds= with FParse::Value. Only the dashed -ExecCmds= is checked, not every
				// ExecCmds= that parser reads, because part of this option still applies in Shipping: IsPlatformIoDispatcherEnabled
				// (IoDispatcherConfig.cpp) reads ExecCmds= in every build, and FLiveLinkModule::OnEngineLoopInitComplete reads a
				// LiveLink preset command from the command line. So the check is not widened to the dash-less form, which is not reported
				{ TEXT("-ExecCmds"), TEXT("-ExecCmds="), EIgnoredMatch::Value },
#endif
#if UE_BUILD_SHIPPING
				// DeviceProfileManager.cpp, UDeviceProfileManager::SetDeviceProfileCVars: DPCVars=, DPCVar= and ForceDPCVars=
				// with FParse::Value under #if !UE_BUILD_SHIPPING. The three keys never match one another: FParse::Value finds a
				// key only at the start of the command line or after a character that is not a letter or digit, so DPCVars=
				// is not found inside ForceDPCVars=, here or in the parser
				{ TEXT("-dpcvars"), TEXT("DPCVars="), EIgnoredMatch::Value },
				{ TEXT("-dpcvar="), TEXT("DPCVar="), EIgnoredMatch::Value },
				{ TEXT("-ForceDPCVars"), TEXT("ForceDPCVars="), EIgnoredMatch::Value },
#endif
#if DISABLE_CHEAT_CVARS || UE_BUILD_SHIPPING
				// ConfigCacheIni.cpp, FConfigCacheIni::LoadConsoleVariablesFromINI: -cvarsini= with FParse::Value under
				// #if !DISABLE_CHEAT_CVARS, then #if !UE_BUILD_SHIPPING (IPlatformFilePak.cpp lets the file be read from
				// outside the paks under both); it uses the value only when it is not empty
				{ TEXT("-cvarsini"), TEXT("-cvarsini="), EIgnoredMatch::NonEmptyValue },
#endif
				{ nullptr, nullptr, EIgnoredMatch::Value } // keeps the list non-empty in builds that apply every option
			};
			const TCHAR* CommandLine = FCommandLine::Get();
			FString Value;
			for (const FIgnoredOption& Option : Ignored)
			{
				if (!Option.Name)
				{
					continue;
				}
				bool bOnCommandLine = false;
				switch (Option.Match)
				{
				case EIgnoredMatch::Value:			bOnCommandLine = FParse::Value(CommandLine, Option.Key, Value); break;
				case EIgnoredMatch::NonEmptyValue:	bOnCommandLine = FParse::Value(CommandLine, Option.Key, Value) && !Value.IsEmpty(); break;
				case EIgnoredMatch::IniSwitch:		bOnCommandLine = HasIniSwitch(CommandLine); break;
				}
				if (bOnCommandLine)
				{
					UE_LOGF(LogConfigProvenance, Warning, "The main parser of %ls is compiled out in this build (%ls).", Option.Name, LexToString(FApp::GetBuildConfiguration()));
					UE::RunResult::Marker(TEXT("ERROR"), FString::Printf(TEXT("{\"kind\": \"ignored_switch\", \"switch\": \"%s\"}"), Option.Name));
				}
			}
		}

		static void EmitConfigMarker()
		{
			WarnIgnoredSwitches();
			FString Out = TEXT("{\"build\": ");
			AppendJsonString(Out, LexToString(FApp::GetBuildConfiguration()));
			Out += TEXT(", \"command_line\": ");
			AppendJsonString(Out, FCommandLine::GetForLogging());
			Out += TEXT(", \"frame\": {");
			bool bFirst = true;
			for (const TCHAR* Name : { TEXT("t.MaxFPS"), TEXT("r.VSync"), TEXT("r.ScreenPercentage"), TEXT("sg.ResolutionQuality"), TEXT("r.AntiAliasingMethod") })
			{
				if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(Name, /*bTrackFrequentCalls*/ false))
				{
					Out += bFirst ? TEXT("") : TEXT(", ");
					bFirst = false;
					AppendJsonString(Out, Name);
					Out += TEXT(": ");
					AppendJsonString(Out, Var->GetString() + TEXT(" (") + SetByName(Var) + TEXT(")"));
				}
			}
			Out += TEXT("}, \"cvars_changed\": [");
			int32 Count = 0;
			int32 Skipped = 0;
			IConsoleManager::Get().ForEachConsoleObjectThatStartsWith(FConsoleObjectVisitor::CreateLambda([&Out, &Count, &Skipped](const TCHAR* Name, IConsoleObject* Object)
			{
				IConsoleVariable* Var = Object ? Object->AsVariable() : nullptr;
				if (!Var || (Var->GetFlags() & ECVF_Unregistered) || Var->GetString() == Var->GetDefaultValue())
				{
					return;
				}
				if (Count >= MaxCVars)
				{
					++Skipped;
					return;
				}
				Out += Count ? TEXT(", ") : TEXT("");
				AppendCVar(Out, Name, Var);
				++Count;
			}));
			Out += FString::Printf(TEXT("], \"cvars_changed_count\": %d, \"cvars_not_listed\": %d}"), Count + Skipped, Skipped);
			UE::RunResult::Marker(TEXT("CONFIG"), Out);
		}

		static std::atomic<bool> GInitialized{false};
	}

	void Private::Initialize()
	{
		bool bExpected = false;
		if (!GInitialized.compare_exchange_strong(bExpected, true))
		{
			return;
		}
		FCoreDelegates::GetOnPostEngineInit().AddStatic(&EmitConfigMarker);
	}
}

#if !NO_CVARS
static FAutoConsoleCommand GConfigExplainCommand(
	TEXT("Config.Explain"),
	TEXT("UE 5.9: Config.Explain <cvar> prints a console variable's value, default, who set it (SetBy) and its flags."),
	FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
		{
			UE_LOGF(LogConfigProvenance, Display, "Usage: Config.Explain <cvar>");
			return;
		}
		IConsoleObject* Object = IConsoleManager::Get().FindConsoleObject(*Args[0], /*bTrackFrequentCalls*/ false);
		IConsoleVariable* Var = Object ? Object->AsVariable() : nullptr;
		if (!Var)
		{
			UE_LOGF(LogConfigProvenance, Display, "Config.Explain: %ls is not a console variable.", *Args[0]);
			return;
		}
		UE_LOGF(LogConfigProvenance, Display, "Config.Explain %ls = %ls (default %ls; set by %ls; flags 0x%08x%ls)", *Args[0], *Var->GetString(),
			*Var->GetDefaultValue(), *UE::ConfigProvenance::Private::SetByName(Var), uint32(Var->GetFlags()),
			(Var->GetFlags() & ECVF_ReadOnly) ? TEXT(", read-only") : TEXT(""));
	}));
#endif
