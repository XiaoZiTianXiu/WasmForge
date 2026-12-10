// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantExternalAgent.h"

#include "Containers/Map.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#if !PLATFORM_WINDOWS
#include <sys/stat.h>
#endif

#include "AIAssistantCurrentConfig.h"
#include "AIAssistantTestFlags.h"
#include "AIAssistantToolset.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace AIAssistantExternalAgentTest
{
	using UE::AIAssistant::FExternalAgentEnvironment;
	using UE::AIAssistant::EExternalAgentNpmSearch;
	using UE::AIAssistant::FExternalAgentLaunch;
	using UE::AIAssistant::FExternalAgentProgramSearch;

	// The spelling the editor approves and runs for a program path.
	FString SpellingOnDisk(const FString& Program)
	{
		FString OnDisk = IFileManager::Get().GetFilenameOnDisk(*Program);
		FPaths::MakePlatformFilename(OnDisk);
		return OnDisk;
	}

	// A directory of empty files under the automation transient directory, deleted on destruction.
	class FScopedProgramDirectory
	{
	public:
		FScopedProgramDirectory() :
			Directory(FPaths::ConvertRelativePathToFull(FPaths::Combine(
				FPaths::AutomationTransientDir(), TEXT("ExternalAgent"), FGuid::NewGuid().ToString())))
		{
		}

		~FScopedProgramDirectory()
		{
			IFileManager::Get().DeleteDirectory(*Directory, /*RequireExists=*/false, /*Tree=*/true);
		}

		FScopedProgramDirectory(const FScopedProgramDirectory&) = delete;
		FScopedProgramDirectory& operator=(const FScopedProgramDirectory&) = delete;

		// On Mac and Linux, the file gets execute permission unless bExecutable is false.
		FString Add(const FString& FileName, bool bExecutable = true) const
		{
			const FString Path = FPaths::Combine(Directory, FileName);
			FFileHelper::SaveStringToFile(FString(), *Path);
#if !PLATFORM_WINDOWS
			chmod(FTCHARToUTF8(*Path).Get(), bExecutable ? 0755 : 0644);
#else
			(void)bExecutable;
#endif
			return SpellingOnDisk(Path);
		}

		const FString Directory;
	};

	// A full path on this platform for a program that the fake environment reports as found.
	FString FakeProgram(const FString& RelativePath)
	{
		return SpellingOnDisk(FPaths::Combine(FPaths::ConvertRelativePathToFull(FPaths::EngineDir()), TEXT("FakeAgents"), RelativePath));
	}

	// The approval detail without the line breaks it adds after path separators.
	FString WithoutPathBreaks(const FText& Detail)
	{
		return Detail.ToString().Replace(TEXT("\u200B"), TEXT(""));
	}

	FString FakeProjectDirectory()
	{
		return FakeProgram(TEXT("Project/"));
	}

	// Records what FindApprovedExternalAgent asked of its environment.
	struct FFakeEnvironment
	{
		TMap<FString, FString> Programs;
		TSet<FString> ApprovedKeys;
		TArray<FString> SearchedNames;
		EExternalAgentNpmSearch NpmSearch = EExternalAgentNpmSearch::NotConsidered;
		TArray<TPair<FExternalAgentLaunch, FString>> Requests;
		TArray<FString> RequestedProjects;

		FExternalAgentEnvironment Make()
		{
			FExternalAgentEnvironment Environment;
			Environment.FindProgram = [this](const FString& Name) -> FExternalAgentProgramSearch
			{
				SearchedNames.Add(Name);
				const FString* Program = Programs.Find(Name);
				return {Program ? *Program : FString(), NpmSearch};
			};
			Environment.IsApproved = [this](const FString& Key) -> bool
			{
				return ApprovedKeys.Contains(Key);
			};
			Environment.RequestApproval = [this](const FExternalAgentLaunch& Agent, const FString& Key, const FString& Project) -> void
			{
				Requests.Emplace(Agent, Key);
				RequestedProjects.Add(Project);
			};
			Environment.ProjectDirectory = FakeProjectDirectory();
			return Environment;
		}
	};

	FString Key(const FExternalAgentLaunch& Agent)
	{
		return UE::AIAssistant::GetExternalAgentApprovalKey(Agent, FakeProjectDirectory());
	}

	FString DescribeAgent(const TOptional<FExternalAgentLaunch>& Agent)
	{
		if (!Agent.IsSet())
		{
			return TEXT("unset");
		}
		return Agent->Command + TEXT(" [") + FString::Join(Agent->Arguments, TEXT(", ")) + TEXT("]");
	}

	UE::AIAssistant::FConversationUpdateEvent MakeUpdate(const TCHAR* ConversationId, EAIAssistantConversationUpdateType UpdateType)
	{
		UE::AIAssistant::FConversationUpdateEvent Event;
		Event.ConversationId = UE::AIAssistant::MakeConversationId(ConversationId);
		Event.UpdateType = UpdateType;
		return Event;
	}
}

BEGIN_DEFINE_SPEC(FAIAssistantExternalAgentTest, "AIAssistant.Assistant.ExternalAgentSettings", AIAssistantTest::Flags)
	TStrongObjectPtr<UAIAssistantContextUser> Settings;
END_DEFINE_SPEC(FAIAssistantExternalAgentTest)

void FAIAssistantExternalAgentTest::Define()
{
	using namespace AIAssistantExternalAgentTest;
	using namespace UE::AIAssistant;

	BeforeEach([this]() -> void
	{
		// A new object copies the developer's own settings from the class default object.
		Settings.Reset(NewObject<UAIAssistantContextUser>(GetTransientPackage()));
		Settings->bUseExternalAgent = true;
		Settings->ExternalAgent = EAIAssistantExternalAgent::ClaudeCode;
		Settings->CustomAgentCommand.Reset();
		Settings->CustomAgentArguments.Reset();
	});

	AfterEach([this]() -> void
	{
		Settings.Reset();
	});

	Describe(TEXT("GetSelectedExternalAgent"), [this]() -> void
	{
		It(TEXT("Selects nothing while the setting is off"), [this]() -> void
		{
			Settings->bUseExternalAgent = false;
			TestEqual(TEXT("Agent"), DescribeAgent(GetSelectedExternalAgent(*Settings)), TEXT("unset"));
		});

		It(TEXT("Runs each preset's ACP command"), [this]() -> void
		{
			const TPair<EAIAssistantExternalAgent, FString> Cases[] = {
				{EAIAssistantExternalAgent::ClaudeCode, TEXT("claude-agent-acp []")},
				{EAIAssistantExternalAgent::Codex, TEXT("codex-acp []")},
				{EAIAssistantExternalAgent::Cursor, TEXT("agent [acp]")},
				{EAIAssistantExternalAgent::OpenCode, TEXT("opencode [acp]")},
				{EAIAssistantExternalAgent::Antigravity, TEXT("agy [acp]")},
			};
			for (const TPair<EAIAssistantExternalAgent, FString>& Case : Cases)
			{
				Settings->ExternalAgent = Case.Key;
				TestEqual(Case.Value, DescribeAgent(GetSelectedExternalAgent(*Settings)), Case.Value);
			}
		});

		It(TEXT("Runs a Custom agent's trimmed command with its arguments as written, leaving out empty ones"), [this]() -> void
		{
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = TEXT("  C:/Tools/my agent.exe ");
			Settings->CustomAgentArguments = {TEXT("--acp"), TEXT(""), TEXT(" two words ")};
			TestEqual(
				TEXT("Agent"), DescribeAgent(GetSelectedExternalAgent(*Settings)),
				TEXT("C:/Tools/my agent.exe [--acp,  two words ]"));
		});

		It(TEXT("Selects nothing for a Custom agent without a command"), [this]() -> void
		{
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			for (const TCHAR* Command : {TEXT(""), TEXT("   ")})
			{
				Settings->CustomAgentCommand = Command;
				TestEqual(Command, DescribeAgent(GetSelectedExternalAgent(*Settings)), TEXT("unset"));
			}
		});
	});

	Describe(TEXT("GetExternalAgentApprovalKey"), [this]() -> void
	{
		It(TEXT("Gives a different key when the project, the program, an argument or the split between parts changes"), [this]() -> void
		{
			const FExternalAgentLaunch Agent{TEXT("C:/a.exe"), {TEXT("x y")}};
			const FString AgentKey = Key(Agent);
			TestNotEqual(TEXT("Project"), GetExternalAgentApprovalKey(Agent, TEXT("C:/Other/")), AgentKey);
			TestNotEqual(TEXT("Program"), Key({TEXT("C:/b.exe"), {TEXT("x y")}}), AgentKey);
			TestNotEqual(TEXT("Argument"), Key({TEXT("C:/a.exe"), {TEXT("x z")}}), AgentKey);
			TestNotEqual(TEXT("Split"), Key({TEXT("C:/a.exe"), {TEXT("x"), TEXT("y")}}), AgentKey);
			TestNotEqual(TEXT("Moved between program and argument"), Key({TEXT("ab"), {}}), Key({TEXT("a"), {TEXT("b")}}));
		});
	});

	Describe(TEXT("GetExternalAgentApprovalDetail"), [this]() -> void
	{
		It(TEXT("Lets a long path wrap after each separator, but not inside an escape"), [this]() -> void
		{
			const FExternalAgentLaunch Agent{
				TEXT("C:\\Users\\a.b\\npm\\opencode.cmd"), {TEXT("--dir=C:/P/x"), TEXT("\\u{41}"), TEXT("a\\\"b"), TEXT("end\\")}};
			TestEqual(
				TEXT("Detail"), GetExternalAgentApprovalDetail(Agent, TEXT("C:/P/")).ToString(),
				TEXT("C:\\\u200BUsers\\\u200Ba.b\\\u200Bnpm\\\u200Bopencode.cmd --dir=C:/\u200BP/\u200Bx \\\\u{41} &quot;a\\\\\\&quot;b&quot; end\\\n\nProject: C:/P/\n\n")
				TEXT("The assistant page controls the agent, including the tools it starts."));
		});

		It(TEXT("Shows hidden characters as escapes, quotes whitespace and escapes markup"), [this]() -> void
		{
			const FExternalAgentLaunch Agent{
				TEXT("C:/Program Files/tool.exe"),
				{TEXT("a\tb"), TEXT("x\ny"), TEXT("safe\u202Etxt.exe"), TEXT("\u2066l\u3164\uFE0Fr"), TEXT("say \"hi\""), TEXT("<b/>")}};
			TestEqual(
				TEXT("Detail"), WithoutPathBreaks(GetExternalAgentApprovalDetail(Agent, TEXT("C:/A&B/"))),
				TEXT("&quot;C:/Program Files/tool.exe&quot; &quot;a\\u{9}b&quot; &quot;x\\u{A}y&quot; safe\\u{202E}txt.exe \\u{2066}l\\u{3164}\\u{FE0F}r ")
				TEXT("&quot;say \\&quot;hi\\&quot;&quot; &lt;b/&gt;\n\nProject: C:/A&amp;B/\n\n")
				TEXT("The assistant page controls the agent, including the tools it starts."));
		});

		It(TEXT("Doubles only the backslashes that could read as the start of an escape"), [this]() -> void
		{
			const FExternalAgentLaunch Agent{
				TEXT("C:\\Tools\\unreal\\agent.exe"),
				{TEXT("\\u{FE0F}"), TEXT("\uFE0F"), TEXT("a\\\"b"), TEXT("c\\\\d"), TEXT("e\\\u3164"), TEXT("end\\")}};
			TestEqual(
				TEXT("Detail"), WithoutPathBreaks(GetExternalAgentApprovalDetail(Agent, TEXT("C:/P/"))),
				TEXT("C:\\Tools\\unreal\\agent.exe \\\\u{FE0F} \\u{FE0F} &quot;a\\\\\\&quot;b&quot; c\\\\\\d e\\\\\\u{3164} end\\\n\nProject: C:/P/\n\n")
				TEXT("The assistant page controls the agent, including the tools it starts."));
		});

		It(TEXT("Escapes characters that reorder or hide their neighbours, and a quoted part's last backslash"), [this]() -> void
		{
			const FExternalAgentLaunch Agent{
				TEXT("C:\\\u0627\\\u0628\\agent.exe"),
				{TEXT("\u05D0"), TEXT("10"), TEXT("\u0661 \u0662"), TEXT("a\u00A0\u2007\u202Fb c"), TEXT("x\U000E0041y"),
					TEXT("\u034F\uFE00\uFFF8\u2065"), TEXT("dir with space\\")}};
			TestEqual(
				TEXT("Detail"), WithoutPathBreaks(GetExternalAgentApprovalDetail(Agent, TEXT("C:/P/"))),
				TEXT("C:\\\\\\u{627}\\\\\\u{628}\\agent.exe \\u{5D0} 10 &quot;\\u{661} \\u{662}&quot; &quot;a\\u{A0}\\u{2007}\\u{202F}b c&quot; ")
				TEXT("x\\u{DB40}\\u{DC41}y \\u{34F}\\u{FE00}\\u{FFF8}\\u{2065} &quot;dir with space\\\\&quot;\n\nProject: C:/P/\n\n")
				TEXT("The assistant page controls the agent, including the tools it starts."));
		});
	});

	Describe(TEXT("FExternalAgentEnvironment"), [this]() -> void
	{
		It(TEXT("Ties approvals to the open project by default"), [this]() -> void
		{
			TestEqual(
				TEXT("Project"), FExternalAgentEnvironment().ProjectDirectory,
				FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
		});
	});

	Describe(TEXT("IsSameExternalAgent"), [this]() -> void
	{
		It(TEXT("Tells agents apart by program and arguments, with case"), [this]() -> void
		{
			const TOptional<FExternalAgentLaunch> Agent = FExternalAgentLaunch{TEXT("C:/a.exe"), {TEXT("x")}};
			TestTrue(TEXT("Same"), IsSameExternalAgent(Agent, FExternalAgentLaunch{TEXT("C:/a.exe"), {TEXT("x")}}));
			TestTrue(TEXT("Both unset"), IsSameExternalAgent({}, {}));
			TestFalse(TEXT("One unset"), IsSameExternalAgent(Agent, {}));
			TestFalse(TEXT("Program case"), IsSameExternalAgent(Agent, FExternalAgentLaunch{TEXT("C:/A.exe"), {TEXT("x")}}));
			TestFalse(TEXT("Argument case"), IsSameExternalAgent(Agent, FExternalAgentLaunch{TEXT("C:/a.exe"), {TEXT("X")}}));
			TestFalse(TEXT("Extra argument"), IsSameExternalAgent(Agent, FExternalAgentLaunch{TEXT("C:/a.exe"), {TEXT("x"), TEXT("y")}}));
		});
	});

	Describe(TEXT("FindApprovedExternalAgent"), [this]() -> void
	{
		It(TEXT("Asks to approve the program found on PATH and runs nothing yet"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Expected{FakeProgram(TEXT("opencode.exe")), {TEXT("acp")}};
			Fake.Programs.Add(TEXT("opencode"), Expected.Command);
			Settings->ExternalAgent = EAIAssistantExternalAgent::OpenCode;

			TestEqual(TEXT("Agent"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make())), TEXT("unset"));
			if (TestEqual(TEXT("Requests"), Fake.Requests.Num(), 1))
			{
				TestEqual(TEXT("Requested agent"), DescribeAgent(Fake.Requests[0].Key), DescribeAgent(Expected));
				TestEqual(TEXT("Requested key"), Fake.Requests[0].Value, Key(Expected));
				TestEqual(TEXT("Requested project"), Fake.RequestedProjects[0], FakeProjectDirectory());
			}
		});

		It(TEXT("Runs the program found once its command line is approved"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Expected{FakeProgram(TEXT("opencode.exe")), {TEXT("acp")}};
			Fake.Programs.Add(TEXT("opencode"), Expected.Command);
			Fake.ApprovedKeys.Add(Key(Expected));
			Settings->ExternalAgent = EAIAssistantExternalAgent::OpenCode;

			TestEqual(TEXT("Agent"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make())), DescribeAgent(Expected));
			TestEqual(TEXT("Requests"), Fake.Requests.Num(), 0);
		});

		It(TEXT("Asks again when the approved program's arguments change"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FString Program = FakeProgram(TEXT("tool.exe"));
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = TEXT("tool");
			Settings->CustomAgentArguments = {TEXT("--unsafe")};
			Fake.Programs.Add(TEXT("tool"), Program);
			Fake.ApprovedKeys.Add(Key({Program, {TEXT("--safe")}}));

			TestEqual(TEXT("Agent"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make())), TEXT("unset"));
			TestEqual(TEXT("Requests"), Fake.Requests.Num(), 1);
		});

		It(TEXT("Neither runs nor asks when the program is missing"), [this]() -> void
		{
			const FScopedProgramDirectory Programs;
			FFakeEnvironment Fake;
			AddExpectedMessage(TEXT("Could not find codex-acp on PATH. Install it"), EAutomationExpectedMessageFlags::Contains, 1);
			AddExpectedMessage(TEXT(" does not exist."), EAutomationExpectedMessageFlags::Contains, 1);

			Settings->ExternalAgent = EAIAssistantExternalAgent::Codex;
			TestEqual(TEXT("Preset"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make())), TEXT("unset"));
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = FPaths::Combine(Programs.Directory, TEXT("missing.exe"));
			TestEqual(TEXT("Full path"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make())), TEXT("unset"));
			TestEqual(TEXT("Requests"), Fake.Requests.Num(), 0);
		});

		It(TEXT("Logs the npm directory when the search for a missing program looked there"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Fake.NpmSearch = EExternalAgentNpmSearch::Searched;
			AddExpectedMessagePlain(TEXT("Could not find codex-acp on PATH or in %APPDATA%\\npm. Install it"), EAutomationExpectedMessageFlags::Contains, 1);

			Settings->ExternalAgent = EAIAssistantExternalAgent::Codex;
			TestEqual(TEXT("Agent"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make())), TEXT("unset"));
		});

		It(TEXT("Uses an existing absolute Custom command without searching PATH"), [this]() -> void
		{
			const FScopedProgramDirectory Programs;
			const FString Program = Programs.Add(TEXT("my-agent.exe"));
			FFakeEnvironment Fake;
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = Program;

			TestEqual(TEXT("Agent"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make())), TEXT("unset"));
			TestEqual(TEXT("Searched names"), Fake.SearchedNames.Num(), 0);
			if (TestEqual(TEXT("Requests"), Fake.Requests.Num(), 1))
			{
				TestEqual(TEXT("Requested program"), Fake.Requests[0].Key.Command, Program);
			}
		});

		It(TEXT("Refuses a relative Custom command path, which depends on the working directory"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			AddExpectedMessage(TEXT("is a relative path"), EAutomationExpectedMessageFlags::Contains, 2);
			for (const TCHAR* Command : {TEXT("bin/agent"), TEXT("bin\\agent")})
			{
				Settings->CustomAgentCommand = Command;
				TestEqual(Command, DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make())), TEXT("unset"));
			}
			TestEqual(TEXT("Searched names"), Fake.SearchedNames.Num(), 0);
			TestEqual(TEXT("Requests"), Fake.Requests.Num(), 0);
		});

#if PLATFORM_WINDOWS
		It(TEXT("Refuses a program path that Windows could resolve to a different file"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Settings->ExternalAgent = EAIAssistantExternalAgent::Cursor;
			const TCHAR* Paths[] = {TEXT("C:agent.cmd"), TEXT("\\bin\\agent.cmd"), TEXT("C:/bin/agent.cmd:stream")};
			AddExpectedMessage(TEXT("which Windows could resolve to a different file"), EAutomationExpectedMessageFlags::Contains, UE_ARRAY_COUNT(Paths));
			for (const TCHAR* Path : Paths)
			{
				Fake.Programs.Add(TEXT("agent"), Path);
				TestEqual(Path, DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make())), TEXT("unset"));
			}
			TestEqual(TEXT("Requests"), Fake.Requests.Num(), 0);
		});

		It(TEXT("Refuses an existing Custom batch file written with a trailing dot, a folder ending in a dot, or a variable"), [this]() -> void
		{
			const FScopedProgramDirectory Programs;
			Programs.Add(TEXT("Tools/agent.cmd"));
			const FString Commands[] = {
				Programs.Add(TEXT("agent.cmd")) + TEXT("."),
				Programs.Add(TEXT("a%PATH%b.cmd")),
				FPaths::Combine(Programs.Directory, TEXT("Tools."), TEXT("agent.cmd"))};
			FFakeEnvironment Fake;
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			AddExpectedMessage(TEXT("which Windows could resolve to a different file"), EAutomationExpectedMessageFlags::Contains, UE_ARRAY_COUNT(Commands));
			for (const FString& Command : Commands)
			{
				TestTrue(TEXT("File exists"), FPaths::FileExists(Command));
				Settings->CustomAgentCommand = Command;
				TestEqual(Command, DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make())), TEXT("unset"));
			}
			TestEqual(TEXT("Requests"), Fake.Requests.Num(), 0);
		});

		It(TEXT("Accepts a program path with a parent folder name or on a network share"), [this]() -> void
		{
			const TCHAR* Paths[] = {TEXT("C:/tools/../agent.cmd"), TEXT("C:\\tools\\.\\agent.cmd"), TEXT("\\\\server\\share\\agent.cmd")};
			for (const TCHAR* Path : Paths)
			{
				FFakeEnvironment Fake;
				Fake.Programs.Add(TEXT("agent"), Path);
				Settings->ExternalAgent = EAIAssistantExternalAgent::Cursor;
				TestEqual(TEXT("Agent"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make())), TEXT("unset"));
				if (TestEqual(Path, Fake.Requests.Num(), 1))
				{
					TestEqual(TEXT("Requested program"), Fake.Requests[0].Key.Command, SpellingOnDisk(Path));
				}
			}
		});

		It(TEXT("Asks once for a program however the settings spell its path"), [this]() -> void
		{
			const FScopedProgramDirectory Programs;
			const FString Program = Programs.Add(TEXT("Agent.cmd"));
			FFakeEnvironment Fake;
			Fake.Programs.Add(TEXT("agent"), FPaths::Combine(Programs.Directory, TEXT("AGENT.CMD")));
			Settings->ExternalAgent = EAIAssistantExternalAgent::Cursor;
			Settings->CustomAgentArguments = {TEXT("acp")};
			FString Typed = Program.ToLower();
			Typed.ReplaceCharInline(TEXT('/'), TEXT('\\'));

			(void)FindApprovedExternalAgent(*Settings, Fake.Make());
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = Typed;
			(void)FindApprovedExternalAgent(*Settings, Fake.Make());

			if (TestEqual(TEXT("Requests"), Fake.Requests.Num(), 2))
			{
				TestEqual(TEXT("Requested program"), Fake.Requests[0].Key.Command, SpellingOnDisk(Program));
				TestEqual(TEXT("Same key"), Fake.Requests[1].Value, Fake.Requests[0].Value);
			}
		});
#else
		It(TEXT("Refuses an existing Custom program without execute permission"), [this]() -> void
		{
			const FScopedProgramDirectory Programs;
			FFakeEnvironment Fake;
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = Programs.Add(TEXT("agent"), /*bExecutable=*/false);
			AddExpectedMessage(TEXT("does not have execute permission"), EAutomationExpectedMessageFlags::Contains, 1);

			TestEqual(TEXT("Agent"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make())), TEXT("unset"));
			TestEqual(TEXT("Requests"), Fake.Requests.Num(), 0);
		});
#endif
	});

	Describe(TEXT("DescribeExternalAgentStatus"), [this]() -> void
	{
		It(TEXT("Reports off while the setting is off"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Settings->bUseExternalAgent = false;
			TestEqual(TEXT("Status"), DescribeExternalAgentStatus(*Settings, Fake.Make(), FString()), TEXT("Off."));
		});

		It(TEXT("Names the configuration file whose agent makes the panel ignore the settings"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Settings->bUseExternalAgent = false;
			TestEqual(
				TEXT("Status"), DescribeExternalAgentStatus(*Settings, Fake.Make(), TEXT("C:/Config/AIAssistant.json")),
				TEXT("C:/Config/AIAssistant.json names an agent, so the assistant panel ignores these settings."));
		});

		It(TEXT("Asks for the program of a Custom agent without one"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			TestEqual(
				TEXT("Status"), DescribeExternalAgentStatus(*Settings, Fake.Make(), FString()),
				TEXT("Enter the program for the Custom agent."));
		});

		It(TEXT("Explains why a Custom command is refused"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = TEXT("bin/agent");
			TestEqual(
				TEXT("Status"), DescribeExternalAgentStatus(*Settings, Fake.Make(), FString()),
				TEXT("bin/agent is a relative path, which depends on the editor's working directory. Give a full path, or a program name found on PATH."));
		});

		It(TEXT("Explains that a Custom full path does not exist"), [this]() -> void
		{
			const FScopedProgramDirectory Programs;
			FFakeEnvironment Fake;
			const FString Program = FPaths::Combine(Programs.Directory, TEXT("missing.exe"));
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = Program;
			const FString ShownProgram = Program.Contains(TEXT(" ")) ? TEXT("\"") + Program + TEXT("\"") : Program;
			TestEqual(
				TEXT("Status"), DescribeExternalAgentStatus(*Settings, Fake.Make(), FString()),
				ShownProgram + TEXT(" does not exist."));
		});

		It(TEXT("Shows a missing Custom command with escapes and asks for its full path"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = TEXT("tool\u202Eexe");
			TestEqual(
				TEXT("Status"), DescribeExternalAgentStatus(*Settings, Fake.Make(), FString()),
				TEXT("Could not find tool\\u{202E}exe on PATH. Give its full path, or install it and restart the editor. If the editor still cannot find it, restart the program you start the editor from, such as the Epic Games Launcher."));
		});

		It(TEXT("Names the npm directory when the search looked there"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Fake.NpmSearch = EExternalAgentNpmSearch::Searched;
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = TEXT("tool");
			TestEqualSensitive(
				TEXT("Status"), DescribeExternalAgentStatus(*Settings, Fake.Make(), FString()),
				FString(TEXT("Could not find tool on PATH or in %APPDATA%\\npm. Give its full path, or install it and restart the editor. If the editor still cannot find it, restart the program you start the editor from, such as the Epic Games Launcher.")));
		});

		It(TEXT("Says that the search left out the npm directory when PATH has no node"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Fake.NpmSearch = EExternalAgentNpmSearch::SkippedWithoutNode;
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = TEXT("tool");
			TestEqualSensitive(
				TEXT("Status"), DescribeExternalAgentStatus(*Settings, Fake.Make(), FString()),
				FString(TEXT("Could not find tool on PATH, and did not add %APPDATA%\\npm to the search because PATH has no node. Give its full path, or install it and restart the editor. If the editor still cannot find it, restart the program you start the editor from, such as the Epic Games Launcher.")));
		});

		It(TEXT("Tells how to install each missing preset, or how to run it as the Custom agent"), [this]() -> void
		{
#if PLATFORM_WINDOWS
			const FString WithNode = TEXT(" If the program is in another directory and PATH has node, select Custom and enter the full path of its .cmd file.");
			const FString WithArguments = TEXT(" If the program is in another directory, select Custom, add acp to its arguments, and enter the program's full path with its file extension.");
#else
			const FString WithNode = TEXT(" If the program is in another directory and PATH has node, select Custom and enter its full path.");
			const FString WithArguments = TEXT(" If the program is in another directory, select Custom, add acp to its arguments, and enter the program's full path.");
#endif
			const TPair<EAIAssistantExternalAgent, FString> Cases[] = {
				{EAIAssistantExternalAgent::ClaudeCode, TEXT("Could not find claude-agent-acp on PATH. Install it with \"npm install -g @agentclientprotocol/claude-agent-acp\", then restart the editor. If the editor still cannot find it, restart the program you start the editor from, such as the Epic Games Launcher.") + WithNode},
				{EAIAssistantExternalAgent::Codex, TEXT("Could not find codex-acp on PATH. Install it with \"npm install -g @agentclientprotocol/codex-acp\", then restart the editor. If the editor still cannot find it, restart the program you start the editor from, such as the Epic Games Launcher.") + WithNode},
				{EAIAssistantExternalAgent::Cursor, TEXT("Could not find agent on PATH. Install the Cursor CLI, then restart the editor. If the editor still cannot find it, restart the program you start the editor from, such as the Epic Games Launcher.") + WithArguments},
				{EAIAssistantExternalAgent::OpenCode, TEXT("Could not find opencode on PATH. Install the OpenCode CLI, then restart the editor. If the editor still cannot find it, restart the program you start the editor from, such as the Epic Games Launcher.") + WithArguments},
				{EAIAssistantExternalAgent::Antigravity, TEXT("Could not find agy on PATH. Install the Antigravity CLI, then restart the editor. If the editor still cannot find it, restart the program you start the editor from, such as the Epic Games Launcher.") + WithArguments}};
			for (const TPair<EAIAssistantExternalAgent, FString>& Case : Cases)
			{
				FFakeEnvironment Fake;
				Settings->ExternalAgent = Case.Key;
				TestEqualSensitive(*Case.Value, DescribeExternalAgentStatus(*Settings, Fake.Make(), FString()), Case.Value);
			}
		});

		It(TEXT("Shows the full command line before and after approval"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Agent{FakeProgram(TEXT("Program Files/agent.exe")), {TEXT("acp")}};
			Fake.Programs.Add(TEXT("agent"), Agent.Command);
			Settings->ExternalAgent = EAIAssistantExternalAgent::Cursor;
			const FString Quoted = TEXT("\"") + Agent.Command + TEXT("\" acp");
			TestEqual(
				TEXT("Before"), DescribeExternalAgentStatus(*Settings, Fake.Make(), FString()),
				TEXT("Asks to run ") + Quoted + TEXT(" when the assistant panel opens."));

			Fake.ApprovedKeys.Add(Key(Agent));
			TestEqual(TEXT("After"), DescribeExternalAgentStatus(*Settings, Fake.Make(), FString()), TEXT("Runs ") + Quoted + TEXT("."));
			TestEqual(TEXT("Requests"), Fake.Requests.Num(), 0);
		});

		It(TEXT("Shows characters that could hide or reorder the command line as escapes"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FString Program = FakeProgram(TEXT("tool.exe"));
			Fake.Programs.Add(TEXT("tool"), Program);
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = TEXT("tool");
			Settings->CustomAgentArguments = {TEXT("a\tb"), TEXT("x\ny"), TEXT("safe\u202Etxt.exe"), TEXT("say \"hi\"")};
			const FString ShownProgram = Program.Contains(TEXT(" ")) ? TEXT("\"") + Program + TEXT("\"") : Program;
			TestEqual(
				TEXT("Status"), DescribeExternalAgentStatus(*Settings, Fake.Make(), FString()),
				TEXT("Asks to run ") + ShownProgram
					+ TEXT(" \"a\\u{9}b\" \"x\\u{A}y\" safe\\u{202E}txt.exe \"say \\\"hi\\\"\" when the assistant panel opens."));
		});

		It(TEXT("Keeps the status out of the config file and away from editing"), [this]() -> void
		{
			const FProperty* Status = FindFProperty<FProperty>(
				UAIAssistantContextUser::StaticClass(), GET_MEMBER_NAME_CHECKED(UAIAssistantContextUser, ExternalAgentStatus));
			if (TestNotNull(TEXT("Property"), Status))
			{
				TestTrue(TEXT("Transient and read-only"), Status->HasAllPropertyFlags(CPF_Transient | CPF_EditConst));
				TestFalse(TEXT("Config"), Status->HasAnyPropertyFlags(CPF_Config));
			}
		});

		It(TEXT("Refreshes after any change, including undo, which names no property"), [this]() -> void
		{
			Settings->bUseExternalAgent = false;
			Settings->ExternalAgentStatus = TEXT("stale");
			FPropertyChangedEvent Event(nullptr);
			Settings->PostEditChangeProperty(Event);
			const FString AgentConfigFile = FindAgentConfigFile();
			TestEqual(
				TEXT("Status"), Settings->ExternalAgentStatus,
				AgentConfigFile.IsEmpty()
					? FString(TEXT("Off."))
					: DescribeExternalAgentStatus(*Settings, FExternalAgentEnvironment(), AgentConfigFile));
		});
	});

	Describe(TEXT("FindProgramOnPath"), [this]() -> void
	{
		It(TEXT("Finds the program in the first absolute PATH directory that has it, quoted or not"), [this]() -> void
		{
			const FScopedProgramDirectory First;
			const FScopedProgramDirectory Second;
			First.Add(TEXT("agent.exe"));
			Second.Add(TEXT("agent.exe"));
			const FString Expected = FPaths::Combine(First.Directory, TEXT("agent.exe"));
			const FString Delimiter = FPlatformMisc::GetPathVarDelimiter();
			const FString Path = FString::Join(TArray<FString>{TEXT("relative/dir"), TEXT(""), TEXT("\"") + First.Directory + TEXT("\""), Second.Directory}, *Delimiter);

			TestEqual(TEXT("Program"), FindProgramOnPath(TEXT("agent.exe"), Path, TEXT("")), Expected);
		});

		It(TEXT("Skips a relative PATH entry even when it holds the program"), [this]() -> void
		{
			const FScopedProgramDirectory Programs;
			Programs.Add(TEXT("agent.exe"));
			const FString Relative = IFileManager::Get().ConvertToRelativePath(*Programs.Directory);

			TestEqual(TEXT("Program"), FindProgramOnPath(TEXT("agent.exe"), Relative, TEXT("")), FString());
		});

#if !PLATFORM_WINDOWS
		It(TEXT("Skips a PATH file without execute permission"), [this]() -> void
		{
			const FScopedProgramDirectory First;
			const FScopedProgramDirectory Second;
			First.Add(TEXT("agent"), /*bExecutable=*/false);
			const FString Expected = Second.Add(TEXT("agent"));
			const FString Path = First.Directory + FPlatformMisc::GetPathVarDelimiter() + Second.Directory;

			TestEqual(TEXT("Program"), FindProgramOnPath(TEXT("agent"), Path, TEXT("")), Expected);
		});
#endif

#if PLATFORM_WINDOWS
		It(TEXT("Resolves a bare name to an npm .cmd shim through PATHEXT"), [this]() -> void
		{
			const FScopedProgramDirectory Programs;
			Programs.Add(TEXT("codex-acp"));
			Programs.Add(TEXT("codex-acp.cmd"));

			TestEqual(
				TEXT("Program"),
				FindProgramOnPath(TEXT("codex-acp"), Programs.Directory, TEXT(".EXE;.CMD")),
				FPaths::Combine(Programs.Directory, TEXT("codex-acp.CMD")));
		});
#endif
	});

	Describe(TEXT("FindProgramOnPathOrInNpmDirectory"), [this]() -> void
	{
		It(TEXT("Finds a program on a PATH that has no node"), [this]() -> void
		{
			const FScopedProgramDirectory OnPath;
			OnPath.Add(TEXT("agent.exe"));

			TestEqual(
				TEXT("Program"),
				FindProgramOnPathOrInNpmDirectory(TEXT("agent.exe"), OnPath.Directory, TEXT(""), FString()).Program,
				FPaths::Combine(OnPath.Directory, TEXT("agent.exe")));
		});

#if PLATFORM_WINDOWS
		It(TEXT("Finds a program on PATH before it searches the npm directory"), [this]() -> void
		{
			const FScopedProgramDirectory OnPath;
			const FScopedProgramDirectory AppData;
			OnPath.Add(TEXT("node.exe"));
			OnPath.Add(TEXT("agent.exe"));
			AppData.Add(TEXT("npm/agent.exe"));

			TestEqual(
				TEXT("Program"),
				FindProgramOnPathOrInNpmDirectory(TEXT("agent.exe"), OnPath.Directory, TEXT(""), AppData.Directory).Program,
				FPaths::Combine(OnPath.Directory, TEXT("agent.exe")));
		});

		It(TEXT("Finds an npm .cmd shim in the npm directory when PATH has node and not the shim"), [this]() -> void
		{
			const FScopedProgramDirectory OnPath;
			const FScopedProgramDirectory AppData;
			OnPath.Add(TEXT("node.exe"));
			AppData.Add(TEXT("npm/codex-acp.cmd"));

			TestEqual(
				TEXT("Program"),
				FindProgramOnPathOrInNpmDirectory(TEXT("codex-acp"), OnPath.Directory, TEXT(".EXE;.CMD"), AppData.Directory).Program,
				FPaths::Combine(AppData.Directory, TEXT("npm"), TEXT("codex-acp.CMD")));
		});

		It(TEXT("Finds an npm .cmd shim when the APPDATA path has a semicolon"), [this]() -> void
		{
			const FScopedProgramDirectory OnPath;
			const FScopedProgramDirectory Profiles;
			OnPath.Add(TEXT("node.exe"));
			Profiles.Add(TEXT("A;B/npm/codex-acp.cmd"));
			const FString AppData = FPaths::Combine(Profiles.Directory, TEXT("A;B"));

			const FExternalAgentProgramSearch Search =
				FindProgramOnPathOrInNpmDirectory(TEXT("codex-acp"), OnPath.Directory, TEXT(".EXE;.CMD"), AppData);
			TestEqual(TEXT("Program"), Search.Program, FPaths::Combine(AppData, TEXT("npm"), TEXT("codex-acp.CMD")));
			TestTrue(TEXT("Searched the npm directory"), Search.NpmSearch == EExternalAgentNpmSearch::Searched);
		});

		It(TEXT("Finds no program in the npm directory when PATH has no node to run it"), [this]() -> void
		{
			const FScopedProgramDirectory OnPath;
			const FScopedProgramDirectory AppData;
			AppData.Add(TEXT("npm/codex-acp.cmd"));

			const FExternalAgentProgramSearch Search =
				FindProgramOnPathOrInNpmDirectory(TEXT("codex-acp"), OnPath.Directory, TEXT(".EXE;.CMD"), AppData.Directory);
			TestEqual(TEXT("Program"), Search.Program, FString());
			TestTrue(TEXT("Skipped the npm directory"), Search.NpmSearch == EExternalAgentNpmSearch::SkippedWithoutNode);
		});

		It(TEXT("Reports a search of the npm directory when PATH has node, but not while APPDATA is unset"), [this]() -> void
		{
			const FScopedProgramDirectory OnPath;
			const FScopedProgramDirectory AppData;
			OnPath.Add(TEXT("node.exe"));

			TestTrue(
				TEXT("APPDATA set"),
				FindProgramOnPathOrInNpmDirectory(TEXT("codex-acp"), OnPath.Directory, TEXT(".EXE;.CMD"), AppData.Directory).NpmSearch
					== EExternalAgentNpmSearch::Searched);
			TestTrue(
				TEXT("APPDATA unset"),
				FindProgramOnPathOrInNpmDirectory(TEXT("codex-acp"), OnPath.Directory, TEXT(".EXE;.CMD"), FString()).NpmSearch
					== EExternalAgentNpmSearch::NotConsidered);
		});
#else
		It(TEXT("Searches only PATH on Mac and Linux"), [this]() -> void
		{
			const FScopedProgramDirectory OnPath;
			const FScopedProgramDirectory AppData;
			OnPath.Add(TEXT("node"));
			AppData.Add(TEXT("npm/agent"));

			const FExternalAgentProgramSearch Search =
				FindProgramOnPathOrInNpmDirectory(TEXT("agent"), OnPath.Directory, TEXT(""), AppData.Directory);
			TestEqual(TEXT("Program"), Search.Program, FString());
			TestTrue(TEXT("Did not consider the npm directory"), Search.NpmSearch == EExternalAgentNpmSearch::NotConsidered);
		});
#endif
	});

	Describe(TEXT("TurnOffDeclinedExternalAgent"), [this]() -> void
	{
		It(TEXT("Turns the mode off and keeps the agent choice while the settings resolve to the declined command line"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Declined{FakeProgram(TEXT("claude-agent-acp.cmd")), {}};
			Fake.Programs.Add(TEXT("claude-agent-acp"), Declined.Command);

			TestTrue(TEXT("Changed"), TurnOffDeclinedExternalAgent(*Settings, Key(Declined), Fake.Make()));
			TestFalse(TEXT("Uses an external agent"), Settings->bUseExternalAgent);
			TestEqual(TEXT("Agent"), Settings->ExternalAgent, EAIAssistantExternalAgent::ClaudeCode);
		});

		It(TEXT("Turns the mode off when the settings spell the declined command line another way"), [this]() -> void
		{
			const FScopedProgramDirectory Programs;
			const FExternalAgentLaunch Declined{Programs.Add(TEXT("claude-agent-acp.exe")), {}};
			FFakeEnvironment Fake;
			Fake.Programs.Add(TEXT("claude-agent-acp"), Declined.Command);
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = Declined.Command;

			TestTrue(TEXT("Changed"), TurnOffDeclinedExternalAgent(*Settings, Key(Declined), Fake.Make()));
			TestFalse(TEXT("Uses an external agent"), Settings->bUseExternalAgent);
		});

		It(TEXT("Reports the change to the settings' listeners"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Declined{FakeProgram(TEXT("claude-agent-acp.cmd")), {}};
			Fake.Programs.Add(TEXT("claude-agent-acp"), Declined.Command);
			FName ChangedProperty;
			Settings->OnSettingChanged().AddLambda([&ChangedProperty](UObject*, FPropertyChangedEvent& Event) -> void
			{
				ChangedProperty = Event.GetPropertyName();
			});

			(void)TurnOffDeclinedExternalAgent(*Settings, Key(Declined), Fake.Make());

			TestEqual(TEXT("Changed property"), ChangedProperty, GET_MEMBER_NAME_CHECKED(UAIAssistantContextUser, bUseExternalAgent));
		});

		It(TEXT("Leaves the settings alone after the user selected another agent"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Declined{FakeProgram(TEXT("claude-agent-acp.cmd")), {}};
			Fake.Programs.Add(TEXT("claude-agent-acp"), Declined.Command);
			Fake.Programs.Add(TEXT("codex-acp"), FakeProgram(TEXT("codex-acp.cmd")));
			Settings->ExternalAgent = EAIAssistantExternalAgent::Codex;

			TestFalse(TEXT("Changed"), TurnOffDeclinedExternalAgent(*Settings, Key(Declined), Fake.Make()));
			TestTrue(TEXT("Uses an external agent"), Settings->bUseExternalAgent);
		});

		It(TEXT("Leaves the settings alone after the user turned the mode off"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Declined{FakeProgram(TEXT("claude-agent-acp.cmd")), {}};
			Fake.Programs.Add(TEXT("claude-agent-acp"), Declined.Command);
			Settings->bUseExternalAgent = false;

			TestFalse(TEXT("Changed"), TurnOffDeclinedExternalAgent(*Settings, Key(Declined), Fake.Make()));
		});
	});

	Describe(TEXT("FExternalAgentApprovalRequests"), [this]() -> void
	{
		It(TEXT("Counts a request as pending for any selection that resolves to its command line"), [this]() -> void
		{
			const FScopedProgramDirectory Programs;
			const FExternalAgentLaunch Requested{Programs.Add(TEXT("agent.exe")), {TEXT("acp")}};
			FFakeEnvironment Fake;
			Fake.Programs.Add(TEXT("agent"), Requested.Command);
			FExternalAgentApprovalRequests Requests;
			Requests.Add(Key(Requested));

			TestTrue(TEXT("Contains"), Requests.Contains(Key(Requested)));
			TestTrue(TEXT("Name on PATH"), Requests.IsPendingFor(FExternalAgentLaunch{TEXT("agent"), {TEXT("acp")}}, Fake.Make()));
			TestTrue(TEXT("Full path"), Requests.IsPendingFor(Requested, Fake.Make()));
			TestFalse(TEXT("Other arguments"), Requests.IsPendingFor(FExternalAgentLaunch{TEXT("agent"), {TEXT("serve")}}, Fake.Make()));
			TestFalse(TEXT("Mode off"), Requests.IsPendingFor(TOptional<FExternalAgentLaunch>(), Fake.Make()));
		});

		It(TEXT("Dismisses and forgets the request for a command line approved another way"), [this]() -> void
		{
			const FExternalAgentLaunch Agent{FakeProgram(TEXT("a.exe")), {TEXT("acp")}};
			int32 Dismissed = 0;
			FExternalAgentApprovalRequests Requests;
			Requests.Add(Key(Agent), [&Dismissed]() -> void { ++Dismissed; });

			Requests.Dismiss(Key(Agent));
			Requests.Dismiss(Key(Agent));
			TestEqual(TEXT("Dismissed"), Dismissed, 1);
			TestFalse(TEXT("Contains"), Requests.Contains(Key(Agent)));
		});

		It(TEXT("Dismisses and forgets the requests for other command lines"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch AgentA{FakeProgram(TEXT("a.exe")), {TEXT("acp")}};
			const FExternalAgentLaunch AgentB{FakeProgram(TEXT("b.exe")), {TEXT("acp")}};
			Fake.Programs.Add(TEXT("a"), AgentA.Command);
			int32 DismissedA = 0;
			int32 DismissedB = 0;
			FExternalAgentApprovalRequests Requests;
			Requests.Add(Key(AgentA), [&DismissedA]() -> void { ++DismissedA; });
			Requests.Add(Key(AgentB), [&DismissedB]() -> void { ++DismissedB; });

			Requests.DismissOthers(FExternalAgentLaunch{TEXT("a"), {TEXT("acp")}}, Fake.Make());

			TestEqual(TEXT("Dismissed selected"), DismissedA, 0);
			TestEqual(TEXT("Dismissed other"), DismissedB, 1);
			TestTrue(TEXT("Keeps selected"), Requests.Contains(Key(AgentA)));
			TestFalse(TEXT("Keeps other"), Requests.Contains(Key(AgentB)));
		});

		It(TEXT("Dismisses every request once the mode is off"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch AgentA{FakeProgram(TEXT("a.exe")), {TEXT("acp")}};
			int32 Dismissed = 0;
			FExternalAgentApprovalRequests Requests;
			Requests.Add(Key(AgentA), [&Dismissed]() -> void { ++Dismissed; });

			Requests.DismissOthers(TOptional<FExternalAgentLaunch>(), Fake.Make());

			TestEqual(TEXT("Dismissed"), Dismissed, 1);
			TestFalse(TEXT("Contains"), Requests.Contains(Key(AgentA)));
		});

		It(TEXT("Releases the command line once its request is answered"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Requested{FakeProgram(TEXT("agent.exe")), {TEXT("acp")}};
			Fake.Programs.Add(TEXT("agent"), Requested.Command);
			FExternalAgentApprovalRequests Requests;
			Requests.Add(Key(Requested));
			Requests.Remove(Key(Requested));

			TestFalse(TEXT("Contains"), Requests.Contains(Key(Requested)));
			TestFalse(TEXT("Pending"), Requests.IsPendingFor(FExternalAgentLaunch{TEXT("agent"), {TEXT("acp")}}, Fake.Make()));
		});
	});

	Describe(TEXT("FindApprovedExternalAgent with a running agent"), [this]() -> void
	{
		It(TEXT("Keeps the running agent while the selected agent cannot start"), [this]() -> void
		{
			const FScopedProgramDirectory Programs;
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Running{Programs.Add(TEXT("running.exe")), {TEXT("acp")}};
			Fake.ApprovedKeys.Add(Key(Running));
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = TEXT("bin/agent");
			TestEqual(TEXT("Refused"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make(), Running)), DescribeAgent(Running));
			Settings->CustomAgentCommand = TEXT("agent");
			TestEqual(TEXT("Not found"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make(), Running)), DescribeAgent(Running));
		});

		It(TEXT("Stops running an agent whose command now finds another program"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Found{FakeProgram(TEXT("other.exe")), {TEXT("acp")}};
			Fake.Programs.Add(TEXT("running"), Found.Command);
			Fake.ApprovedKeys.Add(Key(Found));
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = TEXT("bin/agent");
			AddExpectedMessage(TEXT("Cannot run the external agent"), EAutomationExpectedMessageFlags::Contains, 1);
			const FExternalAgentLaunch Running{TEXT("running"), {TEXT("acp")}};
			TestEqual(TEXT("Other program"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make(), Running)), TEXT("unset"));
		});

		It(TEXT("Runs what the selection resolves to when it can start"), [this]() -> void
		{
			const FScopedProgramDirectory Programs;
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Running{Programs.Add(TEXT("running.exe")), {TEXT("acp")}};
			Fake.ApprovedKeys.Add(Key(Running));
			Fake.Programs.Add(TEXT("agent"), FakeProgram(TEXT("agent.exe")));
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = TEXT("agent");
			TestEqual(TEXT("Needs approval"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make(), Running)), TEXT("unset"));
			TestEqual(TEXT("Requests"), Fake.Requests.Num(), 1);
			Settings->CustomAgentCommand.Reset();
			TestEqual(TEXT("No command"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make(), Running)), TEXT("unset"));
			Settings->bUseExternalAgent = false;
			TestEqual(TEXT("Service"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make(), Running)), TEXT("unset"));
		});

		It(TEXT("Stops running an agent that is no longer approved"), [this]() -> void
		{
			const FScopedProgramDirectory Programs;
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Running{Programs.Add(TEXT("running.exe")), {TEXT("acp")}};
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = TEXT("bin/agent");
			AddExpectedMessage(TEXT("Cannot run the external agent"), EAutomationExpectedMessageFlags::Contains, 1);
			TestEqual(TEXT("Not approved"), DescribeAgent(FindApprovedExternalAgent(*Settings, Fake.Make(), Running)), TEXT("unset"));
		});
	});

	Describe(TEXT("ShouldReplaceExternalAgentBrowser"), [this]() -> void
	{
		const TOptional<FExternalAgentLaunch> None;
		const TOptional<FExternalAgentLaunch> AgentA = FExternalAgentLaunch{TEXT("C:/a.exe"), {TEXT("acp")}};
		const TOptional<FExternalAgentLaunch> AgentB = FExternalAgentLaunch{TEXT("C:/b.exe"), {TEXT("acp")}};

		It(TEXT("Replaces an open panel's browser when the resolved agent changes"), [this, None, AgentA, AgentB]() -> void
		{
			TestTrue(TEXT("Other agent"), ShouldReplaceExternalAgentBrowser(true, AgentB, AgentA, false));
			TestTrue(TEXT("Agent to service"), ShouldReplaceExternalAgentBrowser(true, None, AgentA, false));
			TestTrue(TEXT("Service to agent"), ShouldReplaceExternalAgentBrowser(true, AgentA, None, false));
		});

		It(TEXT("Keeps the page without a panel or when it already runs the resolved agent"), [this, None, AgentA, AgentB]() -> void
		{
			TestFalse(TEXT("No panel"), ShouldReplaceExternalAgentBrowser(false, AgentB, AgentA, false));
			TestFalse(TEXT("Same agent"), ShouldReplaceExternalAgentBrowser(true, AgentA, AgentA, false));
			TestFalse(TEXT("Same service"), ShouldReplaceExternalAgentBrowser(true, None, None, false));
		});

		It(TEXT("Keeps the page while the selected agent awaits approval and nothing else resolves"), [this, None, AgentA, AgentB]() -> void
		{
			TestFalse(TEXT("Pending"), ShouldReplaceExternalAgentBrowser(true, None, AgentA, true));
			TestTrue(TEXT("Pending, file agent"), ShouldReplaceExternalAgentBrowser(true, AgentB, AgentA, true));
		});
	});

	Describe(TEXT("FExternalAgentSwitchWait"), [this]() -> void
	{
		using EUpdate = EAIAssistantConversationUpdateType;
		constexpr double NextRound = FExternalAgentSwitchWait::NextRoundWaitSeconds;
		constexpr double MaxWait = FExternalAgentSwitchWait::MaxWaitSeconds;

		It(TEXT("Switches at once when the page reported no turn"), [this]() -> void
		{
			FExternalAgentSwitchWait Wait;
			Wait.HandleSwitchRequested(0.0);

			TestFalse(TEXT("Waits"), Wait.ShouldWait(0.0));
		});

		It(TEXT("Waits while a turn runs and switches as soon as the user stops it"), [this]() -> void
		{
			FExternalAgentSwitchWait Wait;
			Wait.HandleSwitchRequested(1.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Started), 0.0);
			TestTrue(TEXT("Waits while running"), Wait.ShouldWait(2.0));

			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Stopped), 3.0);
			TestFalse(TEXT("Waits after the stop"), Wait.ShouldWait(3.0));
		});

		It(TEXT("Switches at once after a stop that the page then reports complete"), [this]() -> void
		{
			FExternalAgentSwitchWait Wait;
			Wait.HandleSwitchRequested(1.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Started), 0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Stopped), 3.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Complete), 3.0);

			TestFalse(TEXT("Waits after the stop"), Wait.ShouldWait(3.0));
		});

		It(TEXT("Waits for a next round after a Complete whose start it did not see"), [this]() -> void
		{
			FExternalAgentSwitchWait Wait;
			Wait.HandleSwitchRequested(1.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Complete), 2.0);

			TestTrue(TEXT("Waits for a next round"), Wait.ShouldWait(3.0));
		});

		It(TEXT("Waits for a next round after a stopped conversation starts and completes a new turn"), [this]() -> void
		{
			FExternalAgentSwitchWait Wait;
			Wait.HandleSwitchRequested(0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Stopped), 0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Started), 1.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Complete), 2.0);

			TestTrue(TEXT("Waits for a next round"), Wait.ShouldWait(2.5));
		});

		It(TEXT("Waits for a next round after a round completes, then switches"), [this, NextRound]() -> void
		{
			FExternalAgentSwitchWait Wait;
			Wait.HandleSwitchRequested(5.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Started), 0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Complete), 10.0);

			TestTrue(TEXT("Waits just before the next round's wait ends"), Wait.ShouldWait(10.0 + NextRound - 0.01));
			TestFalse(TEXT("Waits once the next round's wait ends"), Wait.ShouldWait(10.0 + NextRound));
		});

		It(TEXT("Keeps waiting when the next round starts"), [this, NextRound]() -> void
		{
			FExternalAgentSwitchWait Wait;
			Wait.HandleSwitchRequested(5.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Started), 0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Complete), 10.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Started), 11.0);

			TestTrue(TEXT("Waits"), Wait.ShouldWait(10.0 + NextRound + 1.0));
		});

		It(TEXT("Waits until every conversation's turn ends"), [this, NextRound]() -> void
		{
			FExternalAgentSwitchWait Wait;
			Wait.HandleSwitchRequested(0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Started), 0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("b"), EUpdate::Started), 0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Stopped), 1.0);
			TestTrue(TEXT("Waits while one runs"), Wait.ShouldWait(NextRound + 2.0));

			Wait.HandleConversationUpdated(MakeUpdate(TEXT("b"), EUpdate::Stopped), 2.0);
			TestFalse(TEXT("Waits after both end"), Wait.ShouldWait(NextRound + 2.0));
		});

		It(TEXT("Ends only the turn of the conversation the page names"), [this, NextRound]() -> void
		{
			FExternalAgentSwitchWait Wait;
			Wait.HandleSwitchRequested(0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Started), 0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("b"), EUpdate::Stopped), 1.0);

			TestTrue(TEXT("Waits"), Wait.ShouldWait(NextRound + 2.0));
		});

		It(TEXT("Treats message updates and unknown updates as no turn"), [this]() -> void
		{
			FExternalAgentSwitchWait Wait;
			Wait.HandleSwitchRequested(0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::MessagesUpdated), 0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Unknown), 0.0);

			TestFalse(TEXT("Waits"), Wait.ShouldWait(0.0));
		});

		It(TEXT("Switches once the page reports nothing for the longest wait, even while a turn runs"), [this, MaxWait]() -> void
		{
			FExternalAgentSwitchWait Wait;
			Wait.HandleSwitchRequested(5.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Started), 0.0);

			TestTrue(TEXT("Waits just before the longest wait ends"), Wait.ShouldWait(5.0 + MaxWait - 0.01));
			TestFalse(TEXT("Waits once the longest wait ends"), Wait.ShouldWait(5.0 + MaxWait));
		});

		It(TEXT("Measures the longest wait from the page's last report"), [this, MaxWait]() -> void
		{
			FExternalAgentSwitchWait Wait;
			Wait.HandleSwitchRequested(5.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Started), 0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::MessagesUpdated), 100.0);

			TestTrue(TEXT("Waits just before the longest wait after the report ends"), Wait.ShouldWait(100.0 + MaxWait - 0.01));
			TestFalse(TEXT("Waits once the longest wait after the report ends"), Wait.ShouldWait(100.0 + MaxWait));
		});

		It(TEXT("Restarts the longest wait when a later switch is requested"), [this, MaxWait]() -> void
		{
			FExternalAgentSwitchWait Wait;
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Started), 0.0);
			Wait.HandleSwitchRequested(5.0);
			Wait.HandleSwitchRequested(100.0);

			TestTrue(TEXT("Waits past the first request's longest wait"), Wait.ShouldWait(5.0 + MaxWait));
			TestFalse(TEXT("Waits once the later request's longest wait ends"), Wait.ShouldWait(100.0 + MaxWait));
		});

		It(TEXT("Forgets running and completed turns on reset"), [this]() -> void
		{
			FExternalAgentSwitchWait Wait;
			Wait.HandleSwitchRequested(1.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("a"), EUpdate::Started), 0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("b"), EUpdate::Started), 0.0);
			Wait.HandleConversationUpdated(MakeUpdate(TEXT("b"), EUpdate::Complete), 1.0);
			Wait.Reset();

			TestFalse(TEXT("Waits"), Wait.ShouldWait(1.0));
		});
	});

	Describe(TEXT("GetAvailableAgents"), [this]() -> void
	{
		It(TEXT("Lists the service first, then every preset in settings order"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FAvailableAgents Available = GetAvailableAgents(*Settings, Fake.Make(), FString(), {});

			const TCHAR* const ExpectedIds[] = {
				TEXT("eda"), TEXT("claude-code"), TEXT("codex"), TEXT("cursor"), TEXT("opencode"), TEXT("antigravity"), TEXT("custom")};
			if (!TestEqual(TEXT("NumAgents"), Available.Agents.Num(), static_cast<int32>(UE_ARRAY_COUNT(ExpectedIds))))
			{
				return;
			}
			for (int32 Index = 0; Index < Available.Agents.Num(); ++Index)
			{
				TestEqual(*FString::Printf(TEXT("Id[%d]"), Index), Available.Agents[Index].Id, FString(ExpectedIds[Index]));
				TestEqual(*FString::Printf(TEXT("Kind[%d]"), Index), Available.Agents[Index].Kind, FString(Index == 0 ? TEXT("eda") : TEXT("acp")));
			}
			TestTrue(TEXT("ServiceSelectable"), Available.Agents[0].bSelectable);
			TestEqual(TEXT("ClaudeCodeLabel"), Available.Agents[1].Label, FString(TEXT("Claude Code")));
			TestEqual(TEXT("AntigravityLabel"), Available.Agents[5].Label, FString(TEXT("Antigravity")));
			TestEqual(TEXT("CustomLabel"), Available.Agents[6].Label, FString(TEXT("Custom")));
			TestFalse(TEXT("Locked"), Available.LockedReason.IsSet());
			TestEqual(TEXT("Requests"), Fake.Requests.Num(), 0);
		});

		It(TEXT("Resolves each preset's own command, whichever the settings select"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Codex{FakeProgram(TEXT("codex-acp.cmd")), {}};
			const FExternalAgentLaunch OpenCode{FakeProgram(TEXT("opencode.exe")), {TEXT("acp")}};
			Fake.Programs.Add(TEXT("codex-acp"), Codex.Command);
			Fake.Programs.Add(TEXT("opencode"), OpenCode.Command);
			Fake.ApprovedKeys.Add(Key(Codex));

			const FAvailableAgents Available = GetAvailableAgents(*Settings, Fake.Make(), FString(), {});
			if (!TestEqual(TEXT("NumAgents"), Available.Agents.Num(), 7))
			{
				return;
			}
			TestFalse(TEXT("ClaudeCode"), Available.Agents[1].bSelectable);
			TestTrue(TEXT("ClaudeCodeInstallHint"), Available.Agents[1].StatusText.Get(FString()).Contains(TEXT("npm install")));
			TestEqualSensitive(TEXT("ClaudeCodeStatus"), Available.Agents[1].Status.Get(FString()), FString(TEXT("not_found")));
			TestTrue(TEXT("Codex"), Available.Agents[2].bSelectable);
			TestFalse(TEXT("CodexStatusText"), Available.Agents[2].StatusText.IsSet());
			TestFalse(TEXT("CodexStatus"), Available.Agents[2].Status.IsSet());
			TestTrue(TEXT("OpenCode"), Available.Agents[4].bSelectable);
			TestEqualSensitive(TEXT("OpenCodeStatus"), Available.Agents[4].Status.Get(FString()), FString(TEXT("not_approved")));
			TestFalse(TEXT("Custom"), Available.Agents[6].bSelectable);
			TestEqualSensitive(TEXT("CustomStatus"), Available.Agents[6].Status.Get(FString()), FString(TEXT("no_command")));
			TestEqual(TEXT("Requests"), Fake.Requests.Num(), 0);
		});

		It(TEXT("Reports a Custom command the editor refuses to run"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Settings->CustomAgentCommand = TEXT("bin/agent");

			const FAvailableAgents Available = GetAvailableAgents(*Settings, Fake.Make(), FString(), {});
			if (TestEqual(TEXT("NumAgents"), Available.Agents.Num(), 7))
			{
				TestTrue(TEXT("CustomSelectable"), Available.Agents[6].bSelectable);
				TestEqualSensitive(TEXT("CustomStatus"), Available.Agents[6].Status.Get(FString()), FString(TEXT("refused")));
			}
		});

		It(TEXT("Names a Custom agent after its program"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Settings->CustomAgentCommand = FakeProgram(TEXT("Tools/my-agent.exe"));

			const FAvailableAgents Available = GetAvailableAgents(*Settings, Fake.Make(), FString(), {});
			if (TestEqual(TEXT("NumAgents"), Available.Agents.Num(), 7))
			{
				TestEqual(TEXT("CustomLabel"), Available.Agents[6].Label, FString(TEXT("my-agent.exe")));
			}
		});

		It(TEXT("Selects the service while the panel runs no agent, even when the settings select one"), [this]() -> void
		{
			FFakeEnvironment Fake;
			TestEqual(TEXT("SelectedId"), GetAvailableAgents(*Settings, Fake.Make(), FString(), {}).SelectedId, FString(TEXT("eda")));
		});

		It(TEXT("Selects the preset whose program the panel runs"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Codex{FakeProgram(TEXT("codex-acp.cmd")), {}};
			Fake.Programs.Add(TEXT("codex-acp"), Codex.Command);

			TestEqual(TEXT("SelectedId"), GetAvailableAgents(*Settings, Fake.Make(), FString(), Codex).SelectedId, FString(TEXT("codex")));
		});

		It(TEXT("Finds that a preset starts the agent the panel runs"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Codex{FakeProgram(TEXT("codex-acp.cmd")), {}};
			Fake.Programs.Add(TEXT("codex-acp"), Codex.Command);

			TestTrue(TEXT("Codex"), DoesPresetRunAgent(*Settings, Fake.Make(), TEXT("codex"), Codex));
			TestFalse(TEXT("ClaudeCode"), DoesPresetRunAgent(*Settings, Fake.Make(), TEXT("claude-code"), Codex));
			TestFalse(TEXT("Service"), DoesPresetRunAgent(*Settings, Fake.Make(), TEXT("eda"), Codex));
			TestFalse(TEXT("NothingRuns"), DoesPresetRunAgent(*Settings, Fake.Make(), TEXT("codex"), {}));
		});

		It(TEXT("Finds that Custom no longer starts the agent the panel runs once its command changes"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Foo{TEXT("foo"), {}};
			Settings->CustomAgentCommand = TEXT("foo");
			TestTrue(TEXT("Unchanged"), DoesPresetRunAgent(*Settings, Fake.Make(), TEXT("custom"), Foo));

			Settings->CustomAgentCommand = TEXT("bar");
			TestFalse(TEXT("Changed"), DoesPresetRunAgent(*Settings, Fake.Make(), TEXT("custom"), Foo));
		});

		It(TEXT("Prefers the selected preset when several run the same program"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch Codex{FakeProgram(TEXT("codex-acp.cmd")), {}};
			Fake.Programs.Add(TEXT("codex-acp"), Codex.Command);
			Settings->ExternalAgent = EAIAssistantExternalAgent::Custom;
			Settings->CustomAgentCommand = TEXT("codex-acp");

			TestEqual(TEXT("SelectedId"), GetAvailableAgents(*Settings, Fake.Make(), FString(), Codex).SelectedId, FString(TEXT("custom")));
		});

		It(TEXT("Selects Custom and locks the selector for an agent from the configuration file"), [this]() -> void
		{
			FFakeEnvironment Fake;
			const FExternalAgentLaunch FileAgent{FakeProgram(TEXT("file-agent.exe")), {}};

			const FAvailableAgents Available = GetAvailableAgents(*Settings, Fake.Make(), TEXT("AIAssistant.json"), FileAgent);
			TestEqual(TEXT("SelectedId"), Available.SelectedId, FString(TEXT("custom")));
			TestTrue(TEXT("LockedReason"), Available.LockedReason.Get(FString()).Contains(TEXT("AIAssistant.json")));
		});
	});

	Describe(TEXT("GetAvailableAgents reports the request"), [this]() -> void
	{
		It(TEXT("Reports the agent the settings ask for"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Settings->ExternalAgent = EAIAssistantExternalAgent::Codex;
			const FAvailableAgents Available = GetAvailableAgents(*Settings, Fake.Make(), FString(), {});
			TestEqual(TEXT("RequestedAgentId"), Available.RequestedAgentId, FString(TEXT("codex")));
			TestEqual(TEXT("SelectedId"), Available.SelectedId, FString(TEXT("eda")));
			TestEqual(TEXT("Requests"), Fake.Requests.Num(), 0);
		});

		It(TEXT("Reports the service while external-agent mode is off"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Settings->bUseExternalAgent = false;
			TestEqual(
				TEXT("RequestedAgentId"), GetAvailableAgents(*Settings, Fake.Make(), FString(), {}).RequestedAgentId,
				FString(TEXT("eda")));
		});
	});

	Describe(TEXT("SelectExternalAgent"), [this]() -> void
	{
		It(TEXT("Turns the mode off for the service and keeps the agent choice"), [this]() -> void
		{
			TestTrue(TEXT("Known"), SelectExternalAgent(*Settings, TEXT("eda")));
			TestFalse(TEXT("Uses an external agent"), Settings->bUseExternalAgent);
			TestEqual(TEXT("Agent"), Settings->ExternalAgent, EAIAssistantExternalAgent::ClaudeCode);
		});

		It(TEXT("Turns the mode on with the preset"), [this]() -> void
		{
			Settings->bUseExternalAgent = false;
			TestTrue(TEXT("Known"), SelectExternalAgent(*Settings, TEXT("opencode")));
			TestTrue(TEXT("Uses an external agent"), Settings->bUseExternalAgent);
			TestEqual(TEXT("Agent"), Settings->ExternalAgent, EAIAssistantExternalAgent::OpenCode);
		});

		It(TEXT("Reports each change to the settings' listeners once both settings hold the selection"), [this]() -> void
		{
			Settings->bUseExternalAgent = false;
			TArray<FName> ChangedProperties;
			TArray<TOptional<FExternalAgentLaunch>> Selections;
			Settings->OnSettingChanged().AddLambda([&ChangedProperties, &Selections](UObject* Object, FPropertyChangedEvent& Event) -> void
			{
				ChangedProperties.Add(Event.GetPropertyName());
				Selections.Add(GetSelectedExternalAgent(*CastChecked<UAIAssistantContextUser>(Object)));
			});

			SelectExternalAgent(*Settings, TEXT("codex"));

			if (TestEqual(TEXT("NumChanges"), ChangedProperties.Num(), 2))
			{
				TestEqual(TEXT("ChangedProperties[0]"), ChangedProperties[0], GET_MEMBER_NAME_CHECKED(UAIAssistantContextUser, ExternalAgent));
				TestEqual(TEXT("ChangedProperties[1]"), ChangedProperties[1], GET_MEMBER_NAME_CHECKED(UAIAssistantContextUser, bUseExternalAgent));
				TestEqual(TEXT("Selections[0]"), DescribeAgent(Selections[0]), DescribeAgent(FExternalAgentLaunch{TEXT("codex-acp"), {}}));
			}
		});

		It(TEXT("Reports the mode even when the selection is already in place"), [this]() -> void
		{
			int32 NumChanges = 0;
			Settings->OnSettingChanged().AddLambda([&NumChanges](UObject*, FPropertyChangedEvent&) -> void
			{
				++NumChanges;
			});

			TestTrue(TEXT("Known"), SelectExternalAgent(*Settings, TEXT("claude-code")));
			TestEqual(TEXT("NumChanges"), NumChanges, 1);
		});

		It(TEXT("Ignores an unknown agent"), [this]() -> void
		{
			AddExpectedMessage(TEXT("unknown agent"), ELogVerbosity::Warning);
			int32 NumChanges = 0;
			Settings->OnSettingChanged().AddLambda([&NumChanges](UObject*, FPropertyChangedEvent&) -> void
			{
				++NumChanges;
			});

			TestFalse(TEXT("Known"), SelectExternalAgent(*Settings, TEXT("gemini")));
			TestTrue(TEXT("Uses an external agent"), Settings->bUseExternalAgent);
			TestEqual(TEXT("Agent"), Settings->ExternalAgent, EAIAssistantExternalAgent::ClaudeCode);
			TestEqual(TEXT("NumChanges"), NumChanges, 0);
		});
	});

	Describe(TEXT("NeedsAgentSelectionConfirmation"), [this]() -> void
	{
		It(TEXT("Applies the service at once"), [this]() -> void
		{
			TestFalse(TEXT("Needs confirmation"), NeedsAgentSelectionConfirmation(TEXT("eda")));
		});

		It(TEXT("Confirms every external agent"), [this]() -> void
		{
			for (const TCHAR* AgentId : {TEXT("claude-code"), TEXT("codex"), TEXT("cursor"), TEXT("opencode"), TEXT("antigravity"), TEXT("custom")})
			{
				TestTrue(FString::Printf(TEXT("Needs confirmation for %s"), AgentId), NeedsAgentSelectionConfirmation(AgentId));
			}
		});
	});

	Describe(TEXT("IsSelectedAgent"), [this]() -> void
	{
		It(TEXT("Names the service while external-agent mode is off"), [this]() -> void
		{
			Settings->bUseExternalAgent = false;
			TestTrue(TEXT("Service"), IsSelectedAgent(*Settings, TEXT("eda")));
			TestFalse(TEXT("Chosen agent"), IsSelectedAgent(*Settings, TEXT("claude-code")));
		});

		It(TEXT("Names the chosen preset while external-agent mode is on"), [this]() -> void
		{
			TestTrue(TEXT("Chosen agent"), IsSelectedAgent(*Settings, TEXT("claude-code")));
			TestFalse(TEXT("Other agent"), IsSelectedAgent(*Settings, TEXT("codex")));
			TestFalse(TEXT("Service"), IsSelectedAgent(*Settings, TEXT("eda")));
			TestFalse(TEXT("Unknown"), IsSelectedAgent(*Settings, TEXT("gemini")));
		});
	});

	Describe(TEXT("GetAgentSelectionConfirmationText"), [this]() -> void
	{
		It(TEXT("Names the agent and shows the program found and the project"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Fake.Programs.Add(TEXT("codex-acp"), FakeProgram(TEXT("codex-acp.exe")));
			const TOptional<FAgentSelectionConfirmationText> Text =
				GetAgentSelectionConfirmationText(*Settings, TEXT("codex"), Fake.Make());
			if (TestTrue(TEXT("Known"), Text.IsSet()))
			{
				TestTrue(TEXT("Title names the agent"), Text->Title.ToString().Contains(TEXT("Codex")));
				// The run approval's detail, escaped the same way, names the program found and the project.
				const FText ApprovalDetail = GetExternalAgentApprovalDetail(
					FExternalAgentLaunch{FakeProgram(TEXT("codex-acp.exe")), {}}, FakeProjectDirectory());
				TestTrue(TEXT("Detail shows the run approval's detail"), Text->Detail.ToString().Contains(ApprovalDetail.ToString()));
			}
		});

		It(TEXT("Gives Switch the approval for the command line it shows"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Fake.Programs.Add(TEXT("codex-acp"), FakeProgram(TEXT("codex-acp.exe")));
			const FExternalAgentLaunch Found{FakeProgram(TEXT("codex-acp.exe")), {}};
			const TOptional<FAgentSelectionConfirmationText> Text =
				GetAgentSelectionConfirmationText(*Settings, TEXT("codex"), Fake.Make());
			if (TestTrue(TEXT("Known"), Text.IsSet()))
			{
				TestEqual(TEXT("Agent to approve"), DescribeAgent(Text->AgentToApprove), DescribeAgent(Found));
				TestEqual(TEXT("Approval key"), Text->ApprovalKey, Key(Found));
			}
		});

		It(TEXT("Gives Switch nothing to approve for an approved or missing program"), [this]() -> void
		{
			FFakeEnvironment Fake;
			Fake.Programs.Add(TEXT("codex-acp"), FakeProgram(TEXT("codex-acp.exe")));
			Fake.ApprovedKeys.Add(Key(FExternalAgentLaunch{FakeProgram(TEXT("codex-acp.exe")), {}}));
			const TOptional<FAgentSelectionConfirmationText> Approved =
				GetAgentSelectionConfirmationText(*Settings, TEXT("codex"), Fake.Make());
			const TOptional<FAgentSelectionConfirmationText> Missing =
				GetAgentSelectionConfirmationText(*Settings, TEXT("cursor"), Fake.Make());
			if (TestTrue(TEXT("Known"), Approved.IsSet() && Missing.IsSet()))
			{
				TestFalse(TEXT("Approved"), Approved->AgentToApprove.IsSet());
				// Switch dismisses a run approval left pending for the approved command line.
				TestEqual(TEXT("Approved key"), Approved->ApprovalKey, Key(FExternalAgentLaunch{FakeProgram(TEXT("codex-acp.exe")), {}}));
				TestFalse(TEXT("Missing"), Missing->AgentToApprove.IsSet());
				TestTrue(TEXT("Missing key"), Missing->ApprovalKey.IsEmpty());
			}
		});

		It(TEXT("Names a Custom agent by its program and escapes its command"), [this]() -> void
		{
			Settings->CustomAgentCommand = TEXT("C:/Tools/<my>agent.exe");
			FFakeEnvironment Fake;
			const TOptional<FAgentSelectionConfirmationText> Text =
				GetAgentSelectionConfirmationText(*Settings, TEXT("custom"), Fake.Make());
			if (TestTrue(TEXT("Known"), Text.IsSet()))
			{
				TestTrue(TEXT("Title names the program"), Text->Title.ToString().Contains(TEXT("<my>agent.exe")));
				TestFalse(TEXT("Detail holds raw markup"), Text->Detail.ToString().Contains(TEXT("<my>")));
			}
		});

		It(TEXT("Returns unset for an unknown agent"), [this]() -> void
		{
			FFakeEnvironment Fake;
			TestFalse(TEXT("Known"), GetAgentSelectionConfirmationText(*Settings, TEXT("gemini"), Fake.Make()).IsSet());
		});
	});

	Describe(TEXT("FAgentSelectionConfirmations"), [this]() -> void
	{
		constexpr double Delay = FAgentSelectionConfirmations::ConfirmDelaySeconds;

		It(TEXT("Knows which selection the confirmation showing is for"), [this]() -> void
		{
			FAgentSelectionConfirmations Confirmations;
			TestFalse(TEXT("Before"), Confirmations.IsPendingFor(TEXT("codex")));
			(void)Confirmations.HandleRequested(TEXT("codex"), 0.0);
			TestTrue(TEXT("Shown"), Confirmations.IsPendingFor(TEXT("codex")));
			TestFalse(TEXT("Other"), Confirmations.IsPendingFor(TEXT("cursor")));
			Confirmations.HandleWithdrawn(0.0);
			TestFalse(TEXT("Withdrawn"), Confirmations.IsPendingFor(TEXT("codex")));
		});

		It(TEXT("Applies the selection once Switch responds"), [this, Delay]() -> void
		{
			FAgentSelectionConfirmations Confirmations;
			const TOptional<uint32> Serial = Confirmations.HandleRequested(TEXT("codex"), 10.0);
			if (!TestTrue(TEXT("Shows"), Serial.IsSet()))
			{
				return;
			}

			TestFalse(TEXT("Responds before the delay"), Confirmations.IsConfirmEnabled(*Serial, 10.0 + Delay - 0.01));
			TestFalse(TEXT("Applies before the delay"), Confirmations.HandleConfirmed(*Serial, 10.0 + Delay - 0.01).IsSet());
			TestTrue(TEXT("Responds after the delay"), Confirmations.IsConfirmEnabled(*Serial, 10.0 + Delay));
			TestEqual(TEXT("Applies"), Confirmations.HandleConfirmed(*Serial, 10.0 + Delay).Get(FString()), FString(TEXT("codex")));
			TestFalse(TEXT("Applies twice"), Confirmations.HandleConfirmed(*Serial, 10.0 + Delay).IsSet());
		});

		It(TEXT("Lets a newer selection replace the one showing"), [this, Delay]() -> void
		{
			FAgentSelectionConfirmations Confirmations;
			const TOptional<uint32> First = Confirmations.HandleRequested(TEXT("codex"), 0.0);
			const TOptional<uint32> Second = Confirmations.HandleRequested(TEXT("cursor"), 0.5);
			if (!TestTrue(TEXT("Shows both"), First.IsSet() && Second.IsSet()))
			{
				return;
			}

			TestFalse(TEXT("The replaced one applies"), Confirmations.HandleConfirmed(*First, 10.0).IsSet());
			TestFalse(TEXT("The replaced one declines"), Confirmations.HandleDeclined(*First));
			TestFalse(TEXT("The newer one responds before its own delay"), Confirmations.IsConfirmEnabled(*Second, 0.5 + Delay - 0.01));
			TestEqual(TEXT("The newer one applies"), Confirmations.HandleConfirmed(*Second, 0.5 + Delay).Get(FString()), FString(TEXT("cursor")));
		});

		It(TEXT("Shows the page's next selection at once after the user declines"), [this]() -> void
		{
			FAgentSelectionConfirmations Confirmations;
			const TOptional<uint32> Serial = Confirmations.HandleRequested(TEXT("codex"), 0.0);
			if (!TestTrue(TEXT("Shows"), Serial.IsSet()))
			{
				return;
			}

			TestTrue(TEXT("Declines"), Confirmations.HandleDeclined(*Serial));
			TestFalse(TEXT("Applies after declining"), Confirmations.HandleConfirmed(*Serial, 10.0).IsSet());
			TestTrue(TEXT("Shows the next selection"), Confirmations.HandleRequested(TEXT("codex"), 2.0).IsSet());
		});

		It(TEXT("Waits for a withdrawn confirmation to close before showing the next"), [this, Delay]() -> void
		{
			FAgentSelectionConfirmations Confirmations;
			const TOptional<uint32> Serial = Confirmations.HandleRequested(TEXT("codex"), 0.0);
			if (!TestTrue(TEXT("Shows"), Serial.IsSet()))
			{
				return;
			}

			// Withdrawn after it was open for a while, so the wait counts from the withdrawal.
			Confirmations.HandleWithdrawn(2.0);
			TestFalse(TEXT("Applies after the withdrawal"), Confirmations.HandleConfirmed(*Serial, 10.0).IsSet());
			TestFalse(TEXT("Shows the next selection at once"), Confirmations.HandleRequested(TEXT("codex"), 2.0 + Delay - 0.01).IsSet());
			TestTrue(TEXT("Shows the next selection after the delay"), Confirmations.HandleRequested(TEXT("codex"), 2.0 + Delay).IsSet());
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
