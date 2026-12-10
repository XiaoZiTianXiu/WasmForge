// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantExternalAgent.h"

#include "Algo/AnyOf.h"
#include "Algo/Compare.h"
#include "Algo/Find.h"
#include "Containers/ArrayView.h"
#include "Containers/Set.h"
#include "Containers/StringConv.h"
#include "Containers/StringView.h"
#include "CoreGlobals.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Framework/Text/RichTextMarkupProcessing.h"
#include "HAL/FileManager.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Internationalization/TextChar.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Misc/SecureHash.h"
#include "Templates/ValueOrError.h"
#include "Widgets/Notifications/SNotificationList.h"

#if !PLATFORM_WINDOWS
#include <unistd.h>
#endif

#include "AIAssistantLog.h"
#include "AIAssistantToolset.h"

#define LOCTEXT_NAMESPACE "AIAssistantExternalAgent"

namespace UE::AIAssistant
{
	namespace
	{
		// The store lives outside every project, so a project cannot approve its own command.
		const TCHAR* const ApprovalStoreId = TEXT("Epic Games");
		const TCHAR* const ApprovalSection = TEXT("Unreal Engine/AIAssistant/ApprovedAgentCommands");

		// Control and formatting characters, including bidirectional ones, can hide or reorder
		// what the user reads, so FormatCommandLine shows them as escapes. The ranges below are the
		// other invisible characters in the Basic Multilingual Plane: variation selectors, joiners,
		// fillers, unassigned ignorable code points, and no-break spaces, which Linux does not count
		// as whitespace. Characters outside it include invisible tags, so their surrogates are
		// escaped. Right-to-left letters and Arabic digits reorder the separators and parts around
		// them, so they are escaped too.
		bool IsHiddenCharacter(TCHAR Char)
		{
			const uint32 Code = static_cast<uint32>(Char);
			return FTextChar::IsControl(Char) || StringConv::IsHighSurrogate(Char) || StringConv::IsLowSurrogate(Char)
				|| Code == 0x00A0 || Code == 0x034F || Code == 0x115F || Code == 0x1160 || Code == 0x17B4 || Code == 0x17B5
				|| (Code >= 0x180B && Code <= 0x180F) || Code == 0x2007 || Code == 0x202F || Code == 0x2065
				|| Code == 0x3164 || (Code >= 0xFE00 && Code <= 0xFE0F) || Code == 0xFFA0 || (Code >= 0xFFF0 && Code <= 0xFFF8)
				|| (Code >= 0x0660 && Code <= 0x0669) || Code == 0x066B || Code == 0x066C
				|| TextBiDi::ComputeTextDirection(&Char, 0, 1) != TextBiDi::ETextDirection::LeftToRight;
		}

		// Quotes the parts that contain whitespace or a quote, so the user can tell them apart. A
		// backslash that could read as the start of an escape is shown as \\, so each display has one
		// meaning, while the backslashes of a Windows path read as written.
		FString FormatCommandLine(const FExternalAgentLaunch& Agent)
		{
			FString CommandLine;
			auto Append = [&CommandLine](const FString& Part) -> void
			{
				if (!CommandLine.IsEmpty())
				{
					CommandLine += TEXT(' ');
				}
				const bool bQuote = Part.IsEmpty() || Algo::AnyOf(Part, [](TCHAR Char) -> bool
				{
					return FChar::IsWhitespace(Char) || Char == TEXT('"');
				});
				FString Visible;
				for (int32 Index = 0; Index < Part.Len(); ++Index)
				{
					const TCHAR Char = Part[Index];
					const FStringView Rest = FStringView(Part).RightChop(Index + 1);
					// A quoted part's closing quote follows its last character.
					if (Char == TEXT('\\')
						&& (Rest.IsEmpty() ? bQuote
							: Rest[0] == TEXT('\\') || Rest[0] == TEXT('"') || IsHiddenCharacter(Rest[0])
								|| Rest.StartsWith(TEXT("u{"), ESearchCase::CaseSensitive)))
					{
						Visible += TEXT("\\\\");
					}
					else if (Char == TEXT('"'))
					{
						Visible += TEXT("\\\"");
					}
					else if (IsHiddenCharacter(Char))
					{
						Visible += FString::Printf(TEXT("\\u{%X}"), static_cast<uint32>(Char));
					}
					else
					{
						Visible += Char;
					}
				}
				CommandLine += bQuote ? TEXT("\"") + Visible + TEXT("\"") : Visible;
			};
			Append(Agent.Command);
			for (const FString& Argument : Agent.Arguments)
			{
				Append(Argument);
			}
			return CommandLine;
		}

		// Text wraps only between words, and Unicode puts no break inside a Windows path, so the
		// notification would cut off the end of a long path. A zero-width space after each separator
		// lets the path wrap. A backslash that starts an escape keeps the escape on one line.
		FString AddPathBreaks(const FString& CommandLine)
		{
			FString Result;
			Result.Reserve(CommandLine.Len() * 2);
			for (int32 Index = 0; Index < CommandLine.Len(); ++Index)
			{
				const TCHAR Char = CommandLine[Index];
				Result += Char;
				const FStringView Rest = FStringView(CommandLine).RightChop(Index + 1);
				if ((Char == TEXT('\\') || Char == TEXT('/')) && !Rest.IsEmpty() && Rest[0] != TEXT('\\') && Rest[0] != TEXT('"')
					&& !Rest.StartsWith(TEXT("u{"), ESearchCase::CaseSensitive))
				{
					Result += TEXT('\u200B');
				}
			}
			return Result;
		}

		// Windows resolves a path without a drive and separator, such as C:agent.exe or
		// \agent.exe, against the current directory. It also drops a trailing dot from a folder
		// name and trailing dots and spaces from the file name, a later colon names a file stream,
		// and cmd.exe expands variables in a batch file's path. Each of these can run a file other
		// than the one the user approved.
		bool IsFullPath(const FString& Path)
		{
#if PLATFORM_WINDOWS
			const bool bDrivePath = Path.Len() > 2 && FChar::IsAlpha(Path[0]) && Path[1] == TEXT(':')
				&& (Path[2] == TEXT('\\') || Path[2] == TEXT('/'));
			const bool bNetworkPath = Path.StartsWith(TEXT("\\\\")) || Path.StartsWith(TEXT("//"));
			int32 Unused = INDEX_NONE;
			if (!(bDrivePath || bNetworkPath) || Path.RightChop(2).FindChar(TEXT(':'), Unused) || Path.Contains(TEXT("%")))
			{
				return false;
			}
			const TCHAR* const Separators[] = {TEXT("\\"), TEXT("/")};
			TArray<FString> Names;
			Path.ParseIntoArray(Names, Separators, UE_ARRAY_COUNT(Separators));
			return !Names.ContainsByPredicate([](const FString& Name) -> bool
			{
				return Name != TEXT(".") && Name != TEXT("..") && (Name.EndsWith(TEXT(".")) || Name.EndsWith(TEXT(" ")));
			});
#else
			return Path.StartsWith(TEXT("/"));
#endif
		}

		// Mac and Linux shells skip a file without execute permission, where the engine's Linux
		// launcher would add the permission and run it.
		bool IsRunnableFile(const FString& Path)
		{
#if PLATFORM_WINDOWS
			return FPaths::FileExists(Path);
#else
			return FPaths::FileExists(Path) && access(FTCHARToUTF8(*Path).Get(), X_OK) == 0;
#endif
		}

		// Returns the first runnable file that the name matches in the absolute directories, or an empty
		// string. On Windows, a name without an extension also matches each extension in PathExtVariable.
		FString FindProgramInDirectories(
			const FString& Name, TConstArrayView<FString> Directories, const FString& PathExtVariable)
		{
			TArray<FString> Extensions = {FString()};
#if PLATFORM_WINDOWS
			if (FPaths::GetExtension(Name).IsEmpty())
			{
				Extensions.Reset();
				(PathExtVariable.IsEmpty() ? FString(TEXT(".COM;.EXE;.BAT;.CMD")) : PathExtVariable)
					.ParseIntoArray(Extensions, TEXT(";"));
			}
#else
			(void)PathExtVariable;
#endif
			for (const FString& Directory : Directories)
			{
				// A relative entry would resolve against the editor's working directory.
				if (Directory.IsEmpty() || FPaths::IsRelative(Directory))
				{
					continue;
				}
				for (const FString& Extension : Extensions)
				{
					const FString Candidate = FPaths::Combine(Directory, Name + Extension);
					if (IsRunnableFile(Candidate))
					{
						return Candidate;
					}
				}
			}
			return FString();
		}

		// Restarting the editor keeps the PATH of the program that started it, which predates an install that changed PATH.
		FText AddLauncherRestartHint(const FText& Message)
		{
			return FText::Format(LOCTEXT("LauncherRestartHint", "{0} If the editor still cannot find it, restart the program you start the editor from, such as the Epic Games Launcher."), Message);
		}

		// Says that the editor found no program by the name, and names the places the editor searched.
		FText DescribeProgramSearch(const FText& Command, EExternalAgentNpmSearch NpmSearch)
		{
			// The directory is an argument, because the text gatherer would read its backslash and n as a line break.
			const FText NpmDirectory = FText::FromString(TEXT("%APPDATA%\\npm"));
			switch (NpmSearch)
			{
			case EExternalAgentNpmSearch::Searched:
				return FText::Format(
					LOCTEXT("ProgramNotInNpmDirectory", "Could not find {0} on PATH or in {1}."), Command, NpmDirectory);
			case EExternalAgentNpmSearch::SkippedWithoutNode:
				return FText::Format(
					LOCTEXT("ProgramNotOnPathWithoutNode", "Could not find {0} on PATH, and did not add {1} to the search because PATH has no node."),
					Command, NpmDirectory);
			default:
				return FText::Format(LOCTEXT("ProgramNotOnPath", "Could not find {0} on PATH."), Command);
			}
		}

		struct FProgramError
		{
			// Whether the search found no program by the name, as opposed to a command the editor refuses.
			bool bNotFound = false;
			// A sentence that names the command.
			FText Reason;
			// What the search that found no program did about the npm directory.
			EExternalAgentNpmSearch NpmSearch = EExternalAgentNpmSearch::NotConsidered;
		};

		// Returns the full path of the program to run, or why the command cannot run.
		TValueOrError<FString, FProgramError> FindProgram(const FString& Command, const FExternalAgentEnvironment& Environment)
		{
			const FText Shown = FText::FromString(FormatCommandLine(FExternalAgentLaunch{Command, {}}));
			FString Program;
			EExternalAgentNpmSearch NpmSearch = EExternalAgentNpmSearch::NotConsidered;
			if (FPaths::IsRelative(Command))
			{
				// Search only bare program names, because relative paths depend on the editor's working directory.
				if (Command.Contains(TEXT("/")) || Command.Contains(TEXT("\\")))
				{
					return MakeError(FProgramError{false, FText::Format(LOCTEXT("ProgramRelative", "{0} is a relative path, which depends on the editor's working directory. Give a full path, or a program name found on PATH."), Shown)});
				}
				if (Environment.FindProgram)
				{
					FExternalAgentProgramSearch Search = Environment.FindProgram(Command);
					Program = MoveTemp(Search.Program);
					NpmSearch = Search.NpmSearch;
				}
			}
			else if (!FPaths::FileExists(Command))
			{
				return MakeError(FProgramError{false, FText::Format(LOCTEXT("ProgramMissingFile", "{0} does not exist."), Shown)});
			}
			else if (!IsRunnableFile(Command))
			{
				return MakeError(FProgramError{false, FText::Format(LOCTEXT("ProgramNotExecutable", "{0} does not have execute permission."), Shown)});
			}
			else
			{
				Program = Command;
			}
			if (Program.IsEmpty())
			{
				return MakeError(FProgramError{
					true,
					AddLauncherRestartHint(FText::Format(
						LOCTEXT("ProgramNotFoundAdvice", "{0} Install it, then restart the editor, or give a full path."),
						DescribeProgramSearch(Shown, NpmSearch))),
					NpmSearch});
			}
			if (!IsFullPath(Program))
			{
#if PLATFORM_WINDOWS
				return MakeError(FProgramError{false, FText::Format(
					LOCTEXT("ProgramUnsafePath", "{0} resolves to {1}, which Windows could resolve to a different file. Give a full path without a trailing dot or space in any name, a colon after the drive, or a percent sign."),
					Shown, FText::FromString(FormatCommandLine(FExternalAgentLaunch{Program, {}})))});
#else
				return MakeError(FProgramError{false, FText::Format(
					LOCTEXT("ProgramNotFullPath", "{0} resolves to {1}, which is not a full path."),
					Shown, FText::FromString(FormatCommandLine(FExternalAgentLaunch{Program, {}})))});
#endif
			}
			// Windows ignores case and accepts either separator, so one program has many spellings.
			// The spelling on disk gives each program one approval key.
			FString OnDisk = IFileManager::Get().GetFilenameOnDisk(*Program);
			FPaths::MakePlatformFilename(OnDisk);
			return MakeValue(MoveTemp(OnDisk));
		}

		// The page's agent selector names agents by these IDs.
		const TCHAR* const ServiceAgentId = TEXT("eda");
		struct FAgentPreset
		{
			EAIAssistantExternalAgent Agent;
			const TCHAR* Id;
		};
		// In the order the settings list them, which is the order the selector shows them.
		const FAgentPreset AgentPresets[] = {
			{EAIAssistantExternalAgent::ClaudeCode, TEXT("claude-code")},
			{EAIAssistantExternalAgent::Codex, TEXT("codex")},
			{EAIAssistantExternalAgent::Cursor, TEXT("cursor")},
			{EAIAssistantExternalAgent::OpenCode, TEXT("opencode")},
			{EAIAssistantExternalAgent::Antigravity, TEXT("antigravity")},
			{EAIAssistantExternalAgent::Custom, TEXT("custom")},
		};

		const FAgentPreset* FindAgentPreset(const FString& AgentId)
		{
			return Algo::FindByPredicate(
				AgentPresets, [&AgentId](const FAgentPreset& Candidate) -> bool { return AgentId == Candidate.Id; });
		}

		// Returns the command the preset runs, whether or not the settings select it. Returns unset
		// for a blank Custom command.
		TOptional<FExternalAgentLaunch> GetPresetLaunch(const UAIAssistantContextUser& Settings, EAIAssistantExternalAgent Agent)
		{
			switch (Agent)
			{
			case EAIAssistantExternalAgent::ClaudeCode:
				return FExternalAgentLaunch{TEXT("claude-agent-acp"), {}};
			case EAIAssistantExternalAgent::Codex:
				return FExternalAgentLaunch{TEXT("codex-acp"), {}};
			case EAIAssistantExternalAgent::Cursor:
				return FExternalAgentLaunch{TEXT("agent"), {TEXT("acp")}};
			case EAIAssistantExternalAgent::OpenCode:
				return FExternalAgentLaunch{TEXT("opencode"), {TEXT("acp")}};
			case EAIAssistantExternalAgent::Antigravity:
				return FExternalAgentLaunch{TEXT("agy"), {TEXT("acp")}};
			case EAIAssistantExternalAgent::Custom:
			{
				if (Settings.CustomAgentCommand.TrimStartAndEnd().IsEmpty())
				{
					return {};
				}
				// Preferences adds an empty entry before the user types the argument.
				TArray<FString> Arguments = Settings.CustomAgentArguments;
				Arguments.RemoveAll([](const FString& Argument) -> bool { return Argument.IsEmpty(); });
				return FExternalAgentLaunch{Settings.CustomAgentCommand.TrimStartAndEnd(), MoveTemp(Arguments)};
			}
			}
			return {};
		}

		// The name the selector and the confirmation show: the agent's, or a Custom agent's program.
		FString GetPresetLabel(const UAIAssistantContextUser& Settings, const FAgentPreset& Preset)
		{
			const TOptional<FExternalAgentLaunch> Launch = GetPresetLaunch(Settings, Preset.Agent);
			if (Preset.Agent == EAIAssistantExternalAgent::Custom && Launch.IsSet())
			{
				return FPaths::GetCleanFilename(Launch->Command);
			}
			return StaticEnum<EAIAssistantExternalAgent>()->GetDisplayNameTextByValue(static_cast<int64>(Preset.Agent)).ToString();
		}

		enum class EResolvedAgentState : uint8
		{
			Off,
			NoCommand,
			NotFound,
			Refused,
			NotApproved,
			Approved,
		};

		struct FResolvedAgent
		{
			EResolvedAgentState State = EResolvedAgentState::Off;
			// The command as written until a program is found, and the program's full path after that.
			FExternalAgentLaunch Agent;
			FString ApprovalKey;
			// Why the command cannot run, while not found or refused.
			FText Problem;
			// What the search that found no program did about the npm directory.
			EExternalAgentNpmSearch NpmSearch = EExternalAgentNpmSearch::NotConsidered;
		};

		FResolvedAgent ResolveAgent(const TOptional<FExternalAgentLaunch>& Selected, const FExternalAgentEnvironment& Environment)
		{
			FResolvedAgent Resolved;
			if (!Selected.IsSet())
			{
				return Resolved;
			}
			Resolved.Agent = *Selected;
			TValueOrError<FString, FProgramError> Program = FindProgram(Resolved.Agent.Command, Environment);
			if (Program.HasError())
			{
				Resolved.State = Program.GetError().bNotFound ? EResolvedAgentState::NotFound : EResolvedAgentState::Refused;
				Resolved.Problem = Program.GetError().Reason;
				Resolved.NpmSearch = Program.GetError().NpmSearch;
				return Resolved;
			}
			// Approve the program found, so the editor asks again when PATH later finds a different program.
			Resolved.Agent.Command = Program.StealValue();
			Resolved.ApprovalKey = GetExternalAgentApprovalKey(Resolved.Agent, Environment.ProjectDirectory);
			Resolved.State = Environment.IsApproved && Environment.IsApproved(Resolved.ApprovalKey)
				? EResolvedAgentState::Approved
				: EResolvedAgentState::NotApproved;
			return Resolved;
		}

		FResolvedAgent ResolveSelectedAgent(
			const UAIAssistantContextUser& Settings, const FExternalAgentEnvironment& Environment)
		{
			FResolvedAgent Resolved = ResolveAgent(GetSelectedExternalAgent(Settings), Environment);
			if (Resolved.State == EResolvedAgentState::Off && Settings.bUseExternalAgent)
			{
				Resolved.State = EResolvedAgentState::NoCommand;
			}
			return Resolved;
		}

		// Describes an agent whose program the editor did not find: where the editor searched, how to install the
		// agent, and for a preset how to run a program in another directory as the Custom agent.
		FText DescribeMissingProgram(EAIAssistantExternalAgent Agent, const FResolvedAgent& Resolved)
		{
			// Until a program is found, the command is shown as written, with the same escapes.
			const FText NotFound = DescribeProgramSearch(
				FText::FromString(FormatCommandLine(FExternalAgentLaunch{Resolved.Agent.Command, {}})), Resolved.NpmSearch);
			FText Message;
			// The program of an npm package starts the node beside it, or else node by name.
			bool bStartsNode = false;
			switch (Agent)
			{
			case EAIAssistantExternalAgent::ClaudeCode:
				Message = FText::Format(LOCTEXT("StatusInstallClaudeCode", "{0} Install it with \"npm install -g @agentclientprotocol/claude-agent-acp\", then restart the editor."), NotFound);
				bStartsNode = true;
				break;
			case EAIAssistantExternalAgent::Codex:
				Message = FText::Format(LOCTEXT("StatusInstallCodex", "{0} Install it with \"npm install -g @agentclientprotocol/codex-acp\", then restart the editor."), NotFound);
				bStartsNode = true;
				break;
			case EAIAssistantExternalAgent::Cursor:
				Message = FText::Format(LOCTEXT("StatusInstallCursor", "{0} Install the Cursor CLI, then restart the editor."), NotFound);
				break;
			case EAIAssistantExternalAgent::OpenCode:
				Message = FText::Format(LOCTEXT("StatusInstallOpenCode", "{0} Install the OpenCode CLI, then restart the editor."), NotFound);
				break;
			case EAIAssistantExternalAgent::Antigravity:
				Message = FText::Format(LOCTEXT("StatusInstallAntigravity", "{0} Install the Antigravity CLI, then restart the editor."), NotFound);
				break;
			default:
				return AddLauncherRestartHint(FText::Format(
					LOCTEXT("StatusCustomGivePath", "{0} Give its full path, or install it and restart the editor."), NotFound));
			}
			Message = AddLauncherRestartHint(Message);
			// The settings list the Custom agent under this name, which a localized editor translates.
			const FText Custom = StaticEnum<EAIAssistantExternalAgent>()->GetDisplayNameTextByValue(
				static_cast<int64>(EAIAssistantExternalAgent::Custom));
			// On Windows the editor starts a full path as written, and npm writes a script without an extension
			// beside each .cmd file, so the Windows texts name the extension.
			if (bStartsNode)
			{
#if PLATFORM_WINDOWS
				return FText::Format(
					LOCTEXT("StatusUseCustomWithNodeWindows", "{0} If the program is in another directory and PATH has node, select {1} and enter the full path of its .cmd file."),
					Message, Custom);
#else
				return FText::Format(
					LOCTEXT("StatusUseCustomWithNode", "{0} If the program is in another directory and PATH has node, select {1} and enter its full path."),
					Message, Custom);
#endif
			}
			const FText Arguments = FText::FromString(FString::Join(Resolved.Agent.Arguments, TEXT(" ")));
#if PLATFORM_WINDOWS
			return FText::Format(
				LOCTEXT("StatusUseCustomWithArgumentsWindows", "{0} If the program is in another directory, select {1}, add {2} to its arguments, and enter the program's full path with its file extension."),
				Message, Custom, Arguments);
#else
			return FText::Format(
				LOCTEXT("StatusUseCustomWithArguments", "{0} If the program is in another directory, select {1}, add {2} to its arguments, and enter the program's full path."),
				Message, Custom, Arguments);
#endif
		}

		FString DescribeResolvedAgent(const UAIAssistantContextUser& Settings, const FResolvedAgent& Resolved)
		{
			const FText CommandLine = FText::FromString(FormatCommandLine(Resolved.Agent));
			switch (Resolved.State)
			{
			case EResolvedAgentState::NoCommand:
				return LOCTEXT("StatusNoCommand", "Enter the program for the Custom agent.").ToString();
			case EResolvedAgentState::NotFound:
				return DescribeMissingProgram(Settings.ExternalAgent, Resolved).ToString();
			case EResolvedAgentState::Refused:
				return Resolved.Problem.ToString();
			case EResolvedAgentState::NotApproved:
				return FText::Format(
					LOCTEXT("StatusNotApproved", "Asks to run {0} when the assistant panel opens."),
					CommandLine).ToString();
			case EResolvedAgentState::Approved:
				return FText::Format(LOCTEXT("StatusApproved", "Runs {0}."), CommandLine).ToString();
			default:
				return LOCTEXT("StatusOff", "Off.").ToString();
			}
		}

		TOptional<FExternalAgentLaunch> UseResolvedAgent(const FResolvedAgent& Resolved, const FExternalAgentEnvironment& Environment)
		{
			switch (Resolved.State)
			{
			case EResolvedAgentState::NotFound:
			case EResolvedAgentState::Refused:
				// The log stays in English in a localized editor.
				UE_LOGF(LogAIAssistant, Warning, "Cannot run the external agent: %ls", *Resolved.Problem.BuildSourceString());
				return {};
			case EResolvedAgentState::NotApproved:
				if (Environment.RequestApproval)
				{
					Environment.RequestApproval(Resolved.Agent, Resolved.ApprovalKey, Environment.ProjectDirectory);
				}
				return {};
			case EResolvedAgentState::Approved:
				return Resolved.Agent;
			default:
				return {};
			}
		}

		// The panel loads its configuration several times while it opens, so ask once while a
		// request is showing.
		FExternalAgentApprovalRequests PendingRequests;

		TOptional<FExternalAgentLaunch> UseResolvedOrRunningAgent(
			const FResolvedAgent& Resolved,
			const FExternalAgentEnvironment& Environment,
			const TOptional<FExternalAgentLaunch>& RunningAgent)
		{
			if (RunningAgent.IsSet()
				&& (Resolved.State == EResolvedAgentState::NotFound || Resolved.State == EResolvedAgentState::Refused))
			{
				// The running agent goes on running only while it is the approved program it was.
				const FResolvedAgent Running = ResolveAgent(RunningAgent, Environment);
				if (Running.State == EResolvedAgentState::Approved && IsSameExternalAgent(Running.Agent, RunningAgent))
				{
					UE_LOGF(
						LogAIAssistant, Display, "Kept the running agent, because the selected agent cannot start: %ls",
						*Resolved.Problem.BuildSourceString());
					return Running.Agent;
				}
			}
			return UseResolvedAgent(Resolved, Environment);
		}

		FSimpleMulticastDelegate ExternalAgentApproved;

		FAgentSelectionConfirmations AgentSelectionConfirmations;
		TWeakPtr<SNotificationItem> AgentSelectionNotification;
		// The agent the panel ran at the last report to the page. Picking a preset that still starts it
		// needs no confirmation, even while the settings already ask for another agent the panel has not
		// switched to yet.
		TOptional<FExternalAgentLaunch> LastReportedRunningAgent;
		FSimpleMulticastDelegate ExternalAgentSelectionDeclined;
		FSimpleMulticastDelegate AgentSelectionConfirmed;

		FExternalAgentEnvironment MakeEditorExternalAgentEnvironment();

		// Stores readable details, so users can identify approvals outside the editor.
		bool StoreExternalAgentApproval(const FExternalAgentLaunch& Agent, const FString& ApprovalKey, const FString& ProjectDirectory)
		{
			const bool bStored = FPlatformMisc::SetStoredValue(
				ApprovalStoreId, ApprovalSection, ApprovalKey, FormatCommandLine(Agent) + TEXT(" in ") + ProjectDirectory);
			if (!bStored)
			{
				UE_LOGF(LogAIAssistant, Error, "Could not save the approval of an external agent command");
			}
			return bStored;
		}

		void RequestApprovalInEditor(const FExternalAgentLaunch& Agent, const FString& ApprovalKey, const FString& ProjectDirectory)
		{
			check(IsInGameThread());
			if (PendingRequests.Contains(ApprovalKey))
			{
				return;
			}
			const FString CommandLine = FormatCommandLine(Agent);
			UE_LOGF(LogAIAssistant, Display, "Asking to run the external agent %ls", *CommandLine);
			if (!FSlateApplication::IsInitialized())
			{
				return;
			}
			TSharedRef<TWeakPtr<SNotificationItem>> WeakItem = MakeShared<TWeakPtr<SNotificationItem>>();
			PendingRequests.Add(ApprovalKey, [WeakItem]() -> void
			{
				if (const TSharedPtr<SNotificationItem> Item = WeakItem->Pin())
				{
					Item->SetCompletionState(SNotificationItem::CS_None);
					Item->ExpireAndFadeout();
				}
			});
			FNotificationInfo Info(LOCTEXT("ApproveAgentTitle", "Run this agent in the assistant panel for this project?"));
			Info.SubText = GetExternalAgentApprovalDetail(Agent, ProjectDirectory);
			Info.bFireAndForget = false;
			Info.ButtonDetails.Emplace(
				LOCTEXT("AllowAgent", "Allow"),
				LOCTEXT("AllowAgentTooltip", "Remember this command line for this project and start it in the assistant panel."),
				FSimpleDelegate::CreateLambda([WeakItem, Agent, ApprovalKey, ProjectDirectory]() -> void
				{
					PendingRequests.Remove(ApprovalKey);
					const bool bStored = StoreExternalAgentApproval(Agent, ApprovalKey, ProjectDirectory);
					if (const TSharedPtr<SNotificationItem> Item = WeakItem->Pin())
					{
						Item->SetText(bStored
							? LOCTEXT("AgentAllowed", "Starting the agent in the assistant panel.")
							: LOCTEXT("AgentNotStored", "The editor could not save your approval."));
						Item->SetSubText(FText::GetEmpty());
						Item->SetCompletionState(bStored ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
						Item->ExpireAndFadeout();
					}
					if (!bStored)
					{
						return;
					}
					GetMutableDefault<UAIAssistantContextUser>()->RefreshExternalAgentStatus();
					ExternalAgentApproved.Broadcast();
				}),
				SNotificationItem::CS_Pending);
			Info.ButtonDetails.Emplace(
				LOCTEXT("DenyAgent", "Don't Allow"),
				LOCTEXT("DenyAgentTooltip", "Turn off Use External Agent and keep using the Unreal Assistant service."),
				FSimpleDelegate::CreateLambda([WeakItem, ApprovalKey]() -> void
				{
					PendingRequests.Remove(ApprovalKey);
					// A setting left on would ask again on every launch.
					UAIAssistantContextUser* Settings = GetMutableDefault<UAIAssistantContextUser>();
					if (TurnOffDeclinedExternalAgent(*Settings, ApprovalKey, MakeEditorExternalAgentEnvironment()))
					{
						Settings->SaveConfig();
					}
					if (const TSharedPtr<SNotificationItem> Item = WeakItem->Pin())
					{
						Item->SetCompletionState(SNotificationItem::CS_None);
						Item->ExpireAndFadeout();
					}
				}),
				SNotificationItem::CS_Pending);
			*WeakItem = FSlateNotificationManager::Get().AddNotification(Info);
			if (const TSharedPtr<SNotificationItem> Item = WeakItem->Pin())
			{
				Item->SetCompletionState(SNotificationItem::CS_Pending);
			}
			else
			{
				PendingRequests.Remove(ApprovalKey);
			}
		}

		FExternalAgentEnvironment MakeEditorExternalAgentEnvironment()
		{
			FExternalAgentEnvironment Environment;
			// Searched each time: PATH can change while the editor runs, and a found program can stop being
			// runnable. The list resolves a handful of programs, and only when it is sent.
			Environment.FindProgram = [](const FString& Name) -> FExternalAgentProgramSearch
			{
				return FindProgramOnPathOrInNpmDirectory(
					Name,
					FPlatformMisc::GetEnvironmentVariable(TEXT("PATH")),
					FPlatformMisc::GetEnvironmentVariable(TEXT("PATHEXT")),
					FPlatformMisc::GetEnvironmentVariable(TEXT("APPDATA")));
			};
			Environment.IsApproved = [](const FString& ApprovalKey) -> bool
			{
				FString Value;
				return FPlatformMisc::GetStoredValue(ApprovalStoreId, ApprovalSection, ApprovalKey, Value)
					&& !Value.IsEmpty();
			};
			Environment.RequestApproval = &RequestApprovalInEditor;
			return Environment;
		}
	}

	TOptional<FExternalAgentLaunch> GetSelectedExternalAgent(const UAIAssistantContextUser& Settings)
	{
		if (!Settings.bUseExternalAgent)
		{
			return {};
		}
		return GetPresetLaunch(Settings, Settings.ExternalAgent);
	}

	FString GetExternalAgentApprovalKey(const FExternalAgentLaunch& Agent, const FString& ProjectDirectory)
	{
		// Prefix each part with its length, so moving text between parts changes the key.
		FSHA1 Hash;
		auto AddPart = [&Hash](const FString& Part) -> void
		{
			const FTCHARToUTF8 Utf8(*Part, Part.Len());
			Hash.Update(static_cast<uint64>(Utf8.Length()));
			Hash.Update(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		};
		AddPart(ProjectDirectory);
		AddPart(Agent.Command);
		for (const FString& Argument : Agent.Arguments)
		{
			AddPart(Argument);
		}
		return Hash.Finalize().ToString();
	}

	FText GetExternalAgentApprovalDetail(const FExternalAgentLaunch& Agent, const FString& ProjectDirectory)
	{
		// The notification renders its detail as rich text, which reads < and & as markup.
		FString CommandLine = AddPathBreaks(FormatCommandLine(Agent));
		FDefaultRichTextMarkupWriter::EscapeText(CommandLine);
		FString Project = ProjectDirectory;
		FDefaultRichTextMarkupWriter::EscapeText(Project);
		return FText::Format(
			LOCTEXT("ApproveAgentDetail", "{0}\n\nProject: {1}\n\nThe assistant page controls the agent, including the tools it starts."),
			FText::FromString(CommandLine), FText::FromString(Project));
	}

	TOptional<FExternalAgentLaunch> FindApprovedExternalAgent(
		const UAIAssistantContextUser& Settings, const FExternalAgentEnvironment& Environment)
	{
		return UseResolvedAgent(ResolveSelectedAgent(Settings, Environment), Environment);
	}

	TOptional<FExternalAgentLaunch> FindApprovedExternalAgent(
		const UAIAssistantContextUser& Settings,
		const FExternalAgentEnvironment& Environment,
		const TOptional<FExternalAgentLaunch>& RunningAgent)
	{
		return UseResolvedOrRunningAgent(ResolveSelectedAgent(Settings, Environment), Environment, RunningAgent);
	}

	FString DescribeExternalAgentStatus(
		const UAIAssistantContextUser& Settings,
		const FExternalAgentEnvironment& Environment,
		const FString& AgentConfigFile)
	{
		if (!AgentConfigFile.IsEmpty())
		{
			return FText::Format(
				LOCTEXT("StatusOverridden", "{0} names an agent, so the assistant panel ignores these settings."),
				FText::FromString(AgentConfigFile)).ToString();
		}
		return DescribeResolvedAgent(Settings, ResolveSelectedAgent(Settings, Environment));
	}

	TOptional<FExternalAgentLaunch> FindApprovedExternalAgent(const TOptional<FExternalAgentLaunch>& RunningAgent)
	{
		UAIAssistantContextUser* Settings = GetMutableDefault<UAIAssistantContextUser>();
		const FExternalAgentEnvironment Environment = MakeEditorExternalAgentEnvironment();
		const FResolvedAgent Resolved = ResolveSelectedAgent(*Settings, Environment);
		// The configuration names no agent when the panel asks the settings. The program and the
		// stored approvals can change without a settings change, so the status follows each load.
		Settings->ExternalAgentStatus = DescribeResolvedAgent(*Settings, Resolved);
		return UseResolvedOrRunningAgent(Resolved, Environment, RunningAgent);
	}

	bool IsSameExternalAgent(const TOptional<FExternalAgentLaunch>& A, const TOptional<FExternalAgentLaunch>& B)
	{
		if (!A.IsSet() || !B.IsSet())
		{
			return A.IsSet() == B.IsSet();
		}
		auto Equals = [](const FString& Left, const FString& Right) -> bool
		{
			return Left.Equals(Right, ESearchCase::CaseSensitive);
		};
		return Equals(A->Command, B->Command) && Algo::Compare(A->Arguments, B->Arguments, Equals);
	}

	bool TurnOffDeclinedExternalAgent(
		UAIAssistantContextUser& Settings, const FString& DeclinedApprovalKey, const FExternalAgentEnvironment& Environment)
	{
		// An answer to a stale notification must not disable a different command line.
		if (ResolveSelectedAgent(Settings, Environment).ApprovalKey != DeclinedApprovalKey)
		{
			return false;
		}
		FProperty* Property = FindFProperty<FProperty>(
			UAIAssistantContextUser::StaticClass(), GET_MEMBER_NAME_CHECKED(UAIAssistantContextUser, bUseExternalAgent));
		Settings.PreEditChange(Property);
		Settings.bUseExternalAgent = false;
		FPropertyChangedEvent PropertyChangedEvent(Property, EPropertyChangeType::ValueSet);
		Settings.PostEditChangeProperty(PropertyChangedEvent);
		return true;
	}

	FSimpleMulticastDelegate& OnExternalAgentApproved()
	{
		return ExternalAgentApproved;
	}

	bool IsExternalAgentApprovalPending(const TOptional<FExternalAgentLaunch>& SelectedAgent)
	{
		return PendingRequests.IsPendingFor(SelectedAgent, MakeEditorExternalAgentEnvironment());
	}

	bool ShouldReplaceExternalAgentBrowser(
		bool bHasBrowser,
		const TOptional<FExternalAgentLaunch>& LoadedAgent,
		const TOptional<FExternalAgentLaunch>& BrowserAgent,
		bool bSelectedAgentApprovalPending)
	{
		return bHasBrowser
			&& !(bSelectedAgentApprovalPending && !LoadedAgent.IsSet())
			&& !IsSameExternalAgent(LoadedAgent, BrowserAgent);
	}

	FAvailableAgents GetAvailableAgents(
		const UAIAssistantContextUser& Settings,
		const FExternalAgentEnvironment& Environment,
		const FString& AgentConfigFile,
		const TOptional<FExternalAgentLaunch>& RunningAgent)
	{
		FAvailableAgents Available;
		FAvailableAgent& Service = Available.Agents.AddDefaulted_GetRef();
		Service.Id = ServiceAgentId;
		Service.Label = LOCTEXT("ServiceAgentLabel", "Unreal Assistant").ToString();
		Service.Kind = TEXT("eda");
		Service.bSelectable = true;

		// Presets whose command, as written or as found, is the one the panel runs.
		TArray<const FAgentPreset*> RunningPresets;
		for (const FAgentPreset& Preset : AgentPresets)
		{
			FAvailableAgent& Entry = Available.Agents.AddDefaulted_GetRef();
			Entry.Id = Preset.Id;
			Entry.Kind = TEXT("acp");
			Entry.Label = GetPresetLabel(Settings, Preset);
			const TOptional<FExternalAgentLaunch> Launch = GetPresetLaunch(Settings, Preset.Agent);
			// Resolving does not ask for approval. Selecting an agent does, through the settings change.
			const FResolvedAgent Resolved = ResolveAgent(Launch, Environment);
			if (RunningAgent.IsSet() && Launch.IsSet()
				&& (IsSameExternalAgent(RunningAgent, Launch) || IsSameExternalAgent(RunningAgent, Resolved.Agent)))
			{
				RunningPresets.Add(&Preset);
			}
			switch (Resolved.State)
			{
			case EResolvedAgentState::NotFound:
				Entry.bSelectable = false;
				Entry.Status = TEXT("not_found");
				Entry.StatusText = DescribeMissingProgram(Preset.Agent, Resolved).ToString();
				break;
			// The page offers approval for both, and a refused command explains itself in the status text.
			case EResolvedAgentState::Refused:
				Entry.bSelectable = true;
				Entry.Status = TEXT("refused");
				Entry.StatusText = Resolved.Problem.ToString();
				break;
			case EResolvedAgentState::NotApproved:
				Entry.bSelectable = true;
				Entry.Status = TEXT("not_approved");
				Entry.StatusText = FText::Format(
					LOCTEXT("AgentNeedsApproval", "The editor asks before it runs {0}."),
					FText::FromString(FormatCommandLine(Resolved.Agent))).ToString();
				break;
			case EResolvedAgentState::Approved:
				Entry.bSelectable = true;
				break;
			default:
				Entry.bSelectable = false;
				Entry.Status = TEXT("no_command");
				Entry.StatusText = LOCTEXT("StatusNoCommand", "Enter the program for the Custom agent.").ToString();
				break;
			}
		}

		// Select what the panel runs, not what the settings ask for, because a switch can wait for
		// approval or a running turn, and the page changes mode when the selection changes.
		Available.SelectedId = ServiceAgentId;
		if (RunningAgent.IsSet())
		{
			// An agent no preset runs comes from the configuration file, and the selector shows it as Custom.
			Available.SelectedId = TEXT("custom");
			// Several presets can run one program, so prefer the one the settings select.
			const FAgentPreset* const* Selected = RunningPresets.FindByPredicate(
				[&Settings](const FAgentPreset* Preset) -> bool
				{
					return Settings.bUseExternalAgent && Preset->Agent == Settings.ExternalAgent;
				});
			if (Selected != nullptr)
			{
				Available.SelectedId = (*Selected)->Id;
			}
			else if (!RunningPresets.IsEmpty())
			{
				Available.SelectedId = RunningPresets[0]->Id;
			}
		}

		Available.RequestedAgentId = ServiceAgentId;
		if (Settings.bUseExternalAgent)
		{
			const FAgentPreset* Requested = Algo::FindByPredicate(
				AgentPresets, [&Settings](const FAgentPreset& Preset) -> bool { return Preset.Agent == Settings.ExternalAgent; });
			if (Requested != nullptr)
			{
				Available.RequestedAgentId = Requested->Id;
			}
		}

		if (!AgentConfigFile.IsEmpty())
		{
			Available.LockedReason = FText::Format(
				LOCTEXT("AgentSelectionLocked", "{0} names an agent, so the assistant panel runs that agent whatever you select."),
				FText::FromString(AgentConfigFile)).ToString();
		}
		return Available;
	}

	FAvailableAgents GetAvailableAgents(const TOptional<FExternalAgentLaunch>& RunningAgent)
	{
		FAvailableAgents Agents = GetAvailableAgents(
			*GetDefault<UAIAssistantContextUser>(), MakeEditorExternalAgentEnvironment(), FindAgentConfigFile(), RunningAgent);
		LastReportedRunningAgent = RunningAgent;
		return Agents;
	}

	bool DoesPresetRunAgent(
		const UAIAssistantContextUser& Settings,
		const FExternalAgentEnvironment& Environment,
		const FString& AgentId,
		const TOptional<FExternalAgentLaunch>& RunningAgent)
	{
		const FAgentPreset* Preset = FindAgentPreset(AgentId);
		if (Preset == nullptr || !RunningAgent.IsSet())
		{
			return false;
		}
		const TOptional<FExternalAgentLaunch> Launch = GetPresetLaunch(Settings, Preset->Agent);
		return Launch.IsSet()
			&& (IsSameExternalAgent(RunningAgent, Launch)
				|| IsSameExternalAgent(RunningAgent, ResolveAgent(Launch, Environment).Agent));
	}

	bool SelectExternalAgent(UAIAssistantContextUser& Settings, const FString& AgentId)
	{
		bool bUseExternalAgent = false;
		EAIAssistantExternalAgent ExternalAgent = Settings.ExternalAgent;
		if (AgentId != ServiceAgentId)
		{
			const FAgentPreset* Preset = FindAgentPreset(AgentId);
			if (Preset == nullptr)
			{
				UE_LOGF(LogAIAssistant, Warning, "Ignored the assistant page's selection of unknown agent \"%ls\"", *AgentId.Left(64));
				return false;
			}
			bUseExternalAgent = true;
			ExternalAgent = Preset->Agent;
		}

		// Always report the mode, so its listeners tell the page what runs even when nothing changed
		// and the page's selector has moved on its own.
		TArray<FProperty*, TInlineAllocator<2>> Properties;
		if (ExternalAgent != Settings.ExternalAgent)
		{
			Properties.Add(FindFProperty<FProperty>(
				UAIAssistantContextUser::StaticClass(), GET_MEMBER_NAME_CHECKED(UAIAssistantContextUser, ExternalAgent)));
		}
		Properties.Add(FindFProperty<FProperty>(
			UAIAssistantContextUser::StaticClass(), GET_MEMBER_NAME_CHECKED(UAIAssistantContextUser, bUseExternalAgent)));
		for (FProperty* Property : Properties)
		{
			Settings.PreEditChange(Property);
		}
		// Set both before reporting either, so no listener sees a selection the user did not make.
		Settings.ExternalAgent = ExternalAgent;
		Settings.bUseExternalAgent = bUseExternalAgent;
		for (FProperty* Property : Properties)
		{
			FPropertyChangedEvent PropertyChangedEvent(Property, EPropertyChangeType::ValueSet);
			Settings.PostEditChangeProperty(PropertyChangedEvent);
		}
		return true;
	}

	void SelectExternalAgent(const FString& AgentId)
	{
		UAIAssistantContextUser* Settings = GetMutableDefault<UAIAssistantContextUser>();
		if (SelectExternalAgent(*Settings, AgentId))
		{
			Settings->SaveConfig();
		}
	}

	bool NeedsAgentSelectionConfirmation(const FString& AgentId)
	{
		return AgentId != ServiceAgentId;
	}

	bool IsSelectedAgent(const UAIAssistantContextUser& Settings, const FString& AgentId)
	{
		if (AgentId == ServiceAgentId)
		{
			return !Settings.bUseExternalAgent;
		}
		const FAgentPreset* Preset = FindAgentPreset(AgentId);
		return Preset != nullptr && Settings.bUseExternalAgent && Preset->Agent == Settings.ExternalAgent;
	}

	TOptional<FAgentSelectionConfirmationText> GetAgentSelectionConfirmationText(
		const UAIAssistantContextUser& Settings, const FString& AgentId, const FExternalAgentEnvironment& Environment)
	{
		const FAgentPreset* Preset = FindAgentPreset(AgentId);
		if (Preset == nullptr)
		{
			return {};
		}
		FAgentSelectionConfirmationText Text;
		Text.Title = FText::Format(
			LOCTEXT("ConfirmAgentSelectionTitle", "Switch the assistant panel to {0}?"),
			FText::FromString(GetPresetLabel(Settings, *Preset)));
		const FText Origin = LOCTEXT(
			"ConfirmAgentSelectionOrigin", "The assistant page asked for this switch. Switch only if you chose it.");
		const TOptional<FExternalAgentLaunch> Launch = GetPresetLaunch(Settings, Preset->Agent);
		if (!Launch.IsSet())
		{
			Text.Detail = Origin;
			return Text;
		}
		// A program that is not found shows as written, and the panel reports it missing after the switch.
		const FResolvedAgent Resolved = ResolveAgent(Launch, Environment);
		Text.Detail = FText::Format(
			LOCTEXT("ConfirmAgentSelectionDetail", "{0}\n\n{1}"),
			Origin, GetExternalAgentApprovalDetail(Resolved.Agent, Environment.ProjectDirectory));
		Text.ApprovalKey = Resolved.ApprovalKey;
		if (Resolved.State == EResolvedAgentState::NotApproved)
		{
			Text.AgentToApprove = Resolved.Agent;
		}
		return Text;
	}

	FSimpleMulticastDelegate& OnExternalAgentSelectionDeclined()
	{
		return ExternalAgentSelectionDeclined;
	}

	FSimpleMulticastDelegate& OnAgentSelectionConfirmed()
	{
		return AgentSelectionConfirmed;
	}

	void RequestAgentSelection(const FString& AgentId)
	{
		check(IsInGameThread());
		const auto CloseNotification = []() -> void
		{
			if (const TSharedPtr<SNotificationItem> Item = AgentSelectionNotification.Pin())
			{
				Item->SetCompletionState(SNotificationItem::CS_None);
				// Fades out at once, without the fade-in time ExpireAndFadeout waits first, because the
				// page can ask again as soon as one closes.
				Item->Fadeout();
			}
			AgentSelectionNotification.Reset();
		};

		// A repeat of the selection the user is being asked about keeps that confirmation, so a page
		// cannot hold Switch disabled by asking again and again.
		if (AgentSelectionConfirmations.IsPendingFor(AgentId))
		{
			return;
		}
		// The panel already runs what this preset starts, which the user confirmed when it started, so
		// the settings go back to it without asking. A preset whose command changed since is asked.
		if (DoesPresetRunAgent(
				*GetDefault<UAIAssistantContextUser>(), MakeEditorExternalAgentEnvironment(), AgentId,
				LastReportedRunningAgent)
			&& !IsSelectedAgent(*GetDefault<UAIAssistantContextUser>(), AgentId))
		{
			AgentSelectionConfirmations.HandleWithdrawn(FPlatformTime::Seconds());
			CloseNotification();
			SelectExternalAgent(AgentId);
			return;
		}
		if (IsSelectedAgent(*GetDefault<UAIAssistantContextUser>(), AgentId))
		{
			// Nothing changes, but the page asked, so tell it again what runs.
			AgentSelectionConfirmations.HandleWithdrawn(FPlatformTime::Seconds());
			CloseNotification();
			ExternalAgentSelectionDeclined.Broadcast();
			return;
		}
		if (!NeedsAgentSelectionConfirmation(AgentId))
		{
			AgentSelectionConfirmations.HandleWithdrawn(FPlatformTime::Seconds());
			CloseNotification();
			SelectExternalAgent(AgentId);
			return;
		}
		// While the user is asked about one agent, the page cannot ask about another, so confirmations do
		// not pile up. Selections that need no confirmation still apply and withdraw it.
		if (AgentSelectionConfirmations.HasPending())
		{
			ExternalAgentSelectionDeclined.Broadcast();
			return;
		}

		const TOptional<FAgentSelectionConfirmationText> Text = GetAgentSelectionConfirmationText(
			*GetDefault<UAIAssistantContextUser>(), AgentId, MakeEditorExternalAgentEnvironment());
		if (!Text.IsSet())
		{
			UE_LOGF(LogAIAssistant, Warning, "Ignored the assistant page's selection of unknown agent \"%ls\"", *AgentId.Left(64));
			ExternalAgentSelectionDeclined.Broadcast();
			return;
		}
		// Without Slate or its notifications nobody can confirm, so the page is told again what runs.
		if (!FSlateApplication::IsInitialized() || !FSlateNotificationManager::Get().AreNotificationsAllowed())
		{
			ExternalAgentSelectionDeclined.Broadcast();
			return;
		}
		const TOptional<uint32> Serial = AgentSelectionConfirmations.HandleRequested(AgentId, FPlatformTime::Seconds());
		// A replaced confirmation's buttons no longer act, so it only needs to go.
		CloseNotification();
		if (!Serial.IsSet())
		{
			UE_LOGF(LogAIAssistant, Display, "Ignored the assistant page's agent selection, shortly after the page withdrew one");
			ExternalAgentSelectionDeclined.Broadcast();
			return;
		}
		UE_LOGF(LogAIAssistant, Display, "Asking to confirm the assistant page's selection of %ls", *AgentId);

		const uint32 ConfirmationSerial = *Serial;
		// The settings can change while the confirmation is open, so Switch checks that it would still
		// start what the user was shown.
		const FString ShownDetail = Text->Detail.ToString();
		// Switch saves an approval only when the confirmation offered one, for the command line it showed.
		const FString OfferedApprovalKey = Text->AgentToApprove.IsSet() ? Text->ApprovalKey : FString();
		FNotificationInfo Info(Text->Title);
		Info.SubText = Text->Detail;
		Info.bFireAndForget = false;
		Info.FadeOutDuration = 0.25f;
		const auto VisibleWhilePending = FNotificationButtonInfo::FVisibilityDelegate::CreateLambda(
			[](SNotificationItem::ECompletionState State) -> EVisibility
			{
				return State == SNotificationItem::CS_Pending ? EVisibility::Visible : EVisibility::Collapsed;
			});
		Info.ButtonDetails.Emplace(
			LOCTEXT("ConfirmAgentSelection", "Switch"),
			Text->AgentToApprove.IsSet()
				? LOCTEXT("ConfirmAndApproveAgentSelectionTooltip", "Remember this command line for this project and switch the assistant panel to it.")
				: LOCTEXT("ConfirmAgentSelectionTooltip", "Switch the assistant panel to this agent."),
			FSimpleDelegate::CreateLambda([ConfirmationSerial, CloseNotification, ShownDetail, OfferedApprovalKey]() -> void
			{
				const TOptional<FString> Confirmed =
					AgentSelectionConfirmations.HandleConfirmed(ConfirmationSerial, FPlatformTime::Seconds());
				if (!Confirmed.IsSet())
				{
					return;
				}
				CloseNotification();
				const FExternalAgentEnvironment Environment = MakeEditorExternalAgentEnvironment();
				const TOptional<FAgentSelectionConfirmationText> Current =
					GetAgentSelectionConfirmationText(*GetDefault<UAIAssistantContextUser>(), *Confirmed, Environment);
				if (!Current.IsSet() || !Current->Detail.ToString().Equals(ShownDetail, ESearchCase::CaseSensitive))
				{
					UE_LOGF(LogAIAssistant, Warning, "Did not switch agents: the agent's settings or the program found changed while the confirmation was open");
					ExternalAgentSelectionDeclined.Broadcast();
					return;
				}
				// Switch showed what the run approval shows, so it approves the command line too, and the
				// switch does not ask a second time. A failed save leaves the run approval to ask.
				const bool bApproved = Current->AgentToApprove.IsSet()
					? !OfferedApprovalKey.IsEmpty() && Current->ApprovalKey == OfferedApprovalKey
						&& StoreExternalAgentApproval(*Current->AgentToApprove, Current->ApprovalKey, Environment.ProjectDirectory)
					: !Current->ApprovalKey.IsEmpty();
				// An approved command line needs no run approval, so its notification, perhaps left from
				// before another editor approved it, must not act.
				if (bApproved)
				{
					PendingRequests.Dismiss(Current->ApprovalKey);
				}
				SelectExternalAgent(*Confirmed);
				AgentSelectionConfirmed.Broadcast();
			}),
			VisibleWhilePending,
			FNotificationButtonInfo::FIsEnabledDelegate::CreateLambda(
				[ConfirmationSerial](SNotificationItem::ECompletionState) -> bool
				{
					return AgentSelectionConfirmations.IsConfirmEnabled(ConfirmationSerial, FPlatformTime::Seconds());
				}));
		Info.ButtonDetails.Emplace(
			LOCTEXT("DeclineAgentSelection", "Cancel"),
			LOCTEXT("DeclineAgentSelectionTooltip", "Keep what the assistant panel runs now."),
			FSimpleDelegate::CreateLambda([ConfirmationSerial, CloseNotification]() -> void
			{
				if (!AgentSelectionConfirmations.HandleDeclined(ConfirmationSerial))
				{
					return;
				}
				CloseNotification();
				ExternalAgentSelectionDeclined.Broadcast();
			}),
			VisibleWhilePending);
		AgentSelectionNotification = FSlateNotificationManager::Get().AddNotification(Info);
		if (const TSharedPtr<SNotificationItem> Item = AgentSelectionNotification.Pin())
		{
			Item->SetCompletionState(SNotificationItem::CS_Pending);
		}
		else
		{
			(void)AgentSelectionConfirmations.HandleDeclined(ConfirmationSerial);
			ExternalAgentSelectionDeclined.Broadcast();
		}
	}

	TOptional<uint32> FAgentSelectionConfirmations::HandleRequested(const FString& AgentId, double NowSeconds)
	{
		// A request right after a withdrawal waits, which limits how often a new confirmation can
		// appear, so the page cannot stack them up.
		if (!Pending.IsSet() && WithdrawnSeconds.IsSet() && NowSeconds < *WithdrawnSeconds + ConfirmDelaySeconds)
		{
			return {};
		}
		Pending = FPending{++LastSerial, AgentId, NowSeconds};
		return Pending->Serial;
	}

	bool FAgentSelectionConfirmations::IsConfirmEnabled(uint32 Serial, double NowSeconds) const
	{
		return Pending.IsSet() && Pending->Serial == Serial && NowSeconds >= Pending->ShownSeconds + ConfirmDelaySeconds;
	}

	bool FAgentSelectionConfirmations::IsPendingFor(const FString& AgentId) const
	{
		return Pending.IsSet() && Pending->AgentId == AgentId;
	}

	TOptional<FString> FAgentSelectionConfirmations::HandleConfirmed(uint32 Serial, double NowSeconds)
	{
		if (!IsConfirmEnabled(Serial, NowSeconds))
		{
			return {};
		}
		FString AgentId = MoveTemp(Pending->AgentId);
		Pending.Reset();
		return AgentId;
	}

	bool FAgentSelectionConfirmations::HandleDeclined(uint32 Serial)
	{
		if (!Pending.IsSet() || Pending->Serial != Serial)
		{
			return false;
		}
		Pending.Reset();
		return true;
	}

	void FAgentSelectionConfirmations::HandleWithdrawn(double NowSeconds)
	{
		if (Pending.IsSet())
		{
			WithdrawnSeconds = NowSeconds;
		}
		Pending.Reset();
	}

	bool FExternalAgentApprovalRequests::Contains(const FString& ApprovalKey) const
	{
		return Requests.Contains(ApprovalKey);
	}

	void FExternalAgentApprovalRequests::Add(const FString& ApprovalKey, TFunction<void()> Dismiss)
	{
		Requests.Add(ApprovalKey, MoveTemp(Dismiss));
	}

	void FExternalAgentApprovalRequests::Remove(const FString& ApprovalKey)
	{
		Requests.Remove(ApprovalKey);
	}

	void FExternalAgentApprovalRequests::Dismiss(const FString& ApprovalKey)
	{
		TFunction<void()> DismissRequest;
		if (Requests.RemoveAndCopyValue(ApprovalKey, DismissRequest) && DismissRequest)
		{
			DismissRequest();
		}
	}

	bool FExternalAgentApprovalRequests::IsPendingFor(
		const TOptional<FExternalAgentLaunch>& SelectedAgent, const FExternalAgentEnvironment& Environment) const
	{
		const FString ApprovalKey = ResolveAgent(SelectedAgent, Environment).ApprovalKey;
		return !ApprovalKey.IsEmpty() && Requests.Contains(ApprovalKey);
	}

	void FExternalAgentApprovalRequests::DismissOthers(
		const TOptional<FExternalAgentLaunch>& SelectedAgent, const FExternalAgentEnvironment& Environment)
	{
		const FString ApprovalKey = ResolveAgent(SelectedAgent, Environment).ApprovalKey;
		TArray<TFunction<void()>> Dismissals;
		for (auto It = Requests.CreateIterator(); It; ++It)
		{
			if (It->Key != ApprovalKey)
			{
				Dismissals.Add(MoveTemp(It->Value));
				It.RemoveCurrent();
			}
		}
		// Forget the requests before closing their notifications, which can run more editor code.
		for (const TFunction<void()>& Dismiss : Dismissals)
		{
			if (Dismiss)
			{
				Dismiss();
			}
		}
	}

	FString FindProgramOnPath(
		const FString& Name, const FString& PathVariable, const FString& PathExtVariable)
	{
		TArray<FString> Directories;
		PathVariable.ParseIntoArray(Directories, FPlatformMisc::GetPathVarDelimiter());
		for (FString& Directory : Directories)
		{
			Directory.TrimQuotesInline();
		}
		return FindProgramInDirectories(Name, Directories, PathExtVariable);
	}

	FExternalAgentProgramSearch FindProgramOnPathOrInNpmDirectory(
		const FString& Name, const FString& PathVariable, const FString& PathExtVariable, const FString& AppDataVariable)
	{
		FExternalAgentProgramSearch Search;
		Search.Program = FindProgramOnPath(Name, PathVariable, PathExtVariable);
#if PLATFORM_WINDOWS
		const FString NpmDirectory = FPaths::Combine(AppDataVariable, TEXT("npm"));
		// An unset APPDATA gives a relative directory, which no search looks in.
		if (Search.Program.IsEmpty() && !FPaths::IsRelative(NpmDirectory))
		{
			if (FindProgramOnPath(TEXT("node"), PathVariable, PathExtVariable).IsEmpty())
			{
				Search.NpmSearch = EExternalAgentNpmSearch::SkippedWithoutNode;
			}
			else
			{
				// Searched as one directory, because a profile path can contain the delimiter of PATH.
				Search.Program = FindProgramInDirectories(Name, MakeArrayView(&NpmDirectory, 1), PathExtVariable);
				Search.NpmSearch = EExternalAgentNpmSearch::Searched;
			}
		}
#else
		(void)AppDataVariable;
#endif
		return Search;
	}

	void FExternalAgentSwitchWait::HandleConversationUpdated(const FConversationUpdateEvent& Event, double NowSeconds)
	{
		LastEventSeconds = NowSeconds;
		switch (Event.UpdateType)
		{
		case EAIAssistantConversationUpdateType::Started:
			GeneratingConversations.Add(Event.ConversationId);
			StoppedConversations.Remove(Event.ConversationId);
			break;
		case EAIAssistantConversationUpdateType::Complete:
		{
			GeneratingConversations.Remove(Event.ConversationId);
			// The page also reports a stopped turn complete, right after Stopped. A stopped turn has no next round.
			if (StoppedConversations.Remove(Event.ConversationId) == 0)
			{
				LastCompleteSeconds = NowSeconds;
			}
			break;
		}
		case EAIAssistantConversationUpdateType::Stopped:
			GeneratingConversations.Remove(Event.ConversationId);
			StoppedConversations.Add(Event.ConversationId);
			break;
		default:
			break;
		}
	}

	void FExternalAgentSwitchWait::HandleSwitchRequested(double NowSeconds)
	{
		RequestedSeconds = NowSeconds;
	}

	bool FExternalAgentSwitchWait::ShouldWait(double NowSeconds) const
	{
		const double QuietSinceSeconds = FMath::Max(RequestedSeconds, LastEventSeconds.Get(RequestedSeconds));
		if (NowSeconds >= QuietSinceSeconds + MaxWaitSeconds)
		{
			return false;
		}
		return !GeneratingConversations.IsEmpty()
			|| (LastCompleteSeconds.IsSet() && NowSeconds < *LastCompleteSeconds + NextRoundWaitSeconds);
	}

	void FExternalAgentSwitchWait::Reset()
	{
		GeneratingConversations.Reset();
		StoppedConversations.Reset();
		LastCompleteSeconds.Reset();
		LastEventSeconds.Reset();
	}
}

void UAIAssistantContextUser::RefreshExternalAgentStatus()
{
	ExternalAgentStatus = UE::AIAssistant::DescribeExternalAgentStatus(
		*this, UE::AIAssistant::MakeEditorExternalAgentEnvironment(), UE::AIAssistant::FindAgentConfigFile());
}

void UAIAssistantContextUser::PostInitProperties()
{
	Super::PostInitProperties();
	// Commandlets show no preferences, so they skip reading the configuration file and PATH.
	if (HasAnyFlags(RF_ClassDefaultObject) && !IsRunningCommandlet())
	{
		RefreshExternalAgentStatus();
	}
}

#if WITH_EDITOR
void UAIAssistantContextUser::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		UE::AIAssistant::PendingRequests.DismissOthers(
			UE::AIAssistant::GetSelectedExternalAgent(*this), UE::AIAssistant::MakeEditorExternalAgentEnvironment());
	}
	// Undo reports no property, so refresh after every change.
	RefreshExternalAgentStatus();
}
#endif

#undef LOCTEXT_NAMESPACE
