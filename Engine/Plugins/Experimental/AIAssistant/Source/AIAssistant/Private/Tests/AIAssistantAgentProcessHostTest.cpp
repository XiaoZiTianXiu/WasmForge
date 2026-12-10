// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "Misc/AssertionMacros.h"
#include "Misc/AutomationTest.h"
#include "Misc/Base64.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "Templates/Casts.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"

#include "AIAssistantAgentProcessDelegate.h"
#include "AIAssistantAgentProcessHost.h"
#include "AIAssistantConfig.h"
#include "AIAssistantWebApi.h"
#include "Tests/AIAssistantAgentProcessDelegateAccessor.h"
#include "Tests/AIAssistantFakeAgentProcess.h"
#include "Tests/AIAssistantFakeWebJavaScriptDelegateBinder.h"
#include "Tests/AIAssistantFakeWebJavaScriptExecutor.h"
#include "Tests/AIAssistantTestFlags.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::AIAssistant;

namespace
{
	const FString ConfiguredCommand(TEXT("run-agent"));

	// One field makes JSON text comparisons independent of object field order.
	const FString ConfiguredMcpServers(TEXT("[{\"name\":\"unreal\"}]"));

	// A distinct server name distinguishes editor discovery from explicit configuration.
	const FString EditorMcpServersRawJson(TEXT("[{\"name\":\"unreal-mcp\"}]"));

	// The euro sign takes three UTF-8 bytes and one TCHAR.
	const uint32 MultiByteCharacter = 0x20AC;
	const uint8 MultiByteCharacterFirstByte = 0xE2;
	const uint8 MultiByteCharacterSecondByte = 0x82;
	const uint8 MultiByteCharacterThirdByte = 0xAC;

	FString OrEmpty(const TOptional<FString>& Value)
	{
		return Value.Get(FString());
	}

	// Decode an output event's base64 and read the bytes as UTF-8 text.
	FString DecodedOutput(const FAgentProcessEvent& Event)
	{
		TArray<uint8> Bytes;
		if (!Event.Base64.IsSet() || !FBase64::Decode(Event.Base64.GetValue(), Bytes))
		{
			return FString();
		}
		return FString::ConstructFromPtrSize(
			reinterpret_cast<const UTF8CHAR*>(Bytes.GetData()), Bytes.Num());
	}
}

BEGIN_DEFINE_SPEC(FAIAssistantAgentProcessHostTest,
	"AIAssistant.Assistant.AgentProcessHost",
	AIAssistantTest::Flags)

	// Host harness with fake processes and JavaScript execution.
	class FHarness
	{
	public:
		// To omit the configured agent, pass false. InEditorMcpServers stands in for the editor's
		// MCP server. When it is unset, the host gets no finder, as in a host without an editor.
		explicit FHarness(
			const FString& McpServersRawJson = FString(),
			bool bConfigureAgent = true,
			TOptional<FString> InEditorMcpServers = {},
			TArray<FString> AgentArguments = {},
			const FString& AgentCommand = ConfiguredCommand) :
			EditorMcpServers(MoveTemp(InEditorMcpServers))
		{
			FConfig Config;
			if (bConfigureAgent)
			{
				FAgentConfig& Agent = Config.Agent.Emplace();
				Agent.Command = AgentCommand;
				Agent.Arguments = MoveTemp(AgentArguments);
			}
			Config.McpServersRawJson = McpServersRawJson;

			FEditorMcpServersFinder FindEditorMcpServers;
			if (EditorMcpServers.IsSet())
			{
				FindEditorMcpServers = [this]() -> TOptional<FString>
				{
					++NumFindEditorMcpServersCalls;
					return EditorMcpServers;
				};
			}
			Host = MakeUnique<FAgentProcessHost>(
				Executor, AgentProcessDelegateOwner.Get(), MoveTemp(Config), ProcessFactory.Get(),
				UnbindDelegate, MoveTemp(FindEditorMcpServers));

			if (const FFakeWebJavaScriptDelegateBinder::BoundObject* Bound =
					Binder.BoundObjects.Find(UAIAssistantAgentProcessDelegate::Name))
			{
				PageObject = Cast<UAIAssistantAgentProcessDelegate>(Bound->Object.Get());
			}
		}

		// Make another host on the same browser window, as the panel does when it returns to
		// external agent mode.
		TUniquePtr<FAgentProcessHost> CreateHost()
		{
			FConfig Config;
			Config.Agent.Emplace().Command = ConfiguredCommand;
			return MakeUnique<FAgentProcessHost>(
				Executor, AgentProcessDelegateOwner.Get(), MoveTemp(Config), ProcessFactory.Get(),
				UnbindDelegate);
		}

		// Check PageObject before invoking the page's delegate methods.
		void Environment(const FString& RequestId)
		{
			FAgentProcessDelegateAccessor::CallEnvironment(*PageObject, RequestId);
		}

		void Open(const FString& RequestId)
		{
			FAgentProcessDelegateAccessor::CallOpen(*PageObject, RequestId);
		}

		void Write(const FString& ChannelId, const FString& Payload)
		{
			FAgentProcessDelegateAccessor::CallWrite(*PageObject, ChannelId, Payload);
		}

		void Close(const FString& ChannelId)
		{
			FAgentProcessDelegateAccessor::CallClose(*PageObject, ChannelId);
		}

		TArray<FString> EventJsons() const
		{
			const FString Prefix = FString::Printf(
				TEXT("%s?.%s?.("),
				*FWebApi::WebApiObjectName,
				*FAgentProcessHost::OnAgentProcessEventFunctionName);
			TArray<FString> Jsons;
			for (const FString& JavaScriptText : Executor.ExecutedJavaScriptText)
			{
				FString& EventJson = Jsons.Add_GetRef(JavaScriptText);
				verify(EventJson.RemoveFromStart(Prefix));
				verify(EventJson.RemoveFromEnd(TEXT(");")));
			}
			return Jsons;
		}

		TArray<FAgentProcessEvent> Events() const
		{
			TArray<FAgentProcessEvent> ParsedEvents;
			for (const FString& EventJson : EventJsons())
			{
				verify(ParsedEvents.AddDefaulted_GetRef().FromJson(EventJson));
			}
			return ParsedEvents;
		}

		TArray<FAgentProcessEvent> EventsOfKind(const FString& Kind) const
		{
			return Events().FilterByPredicate(
				[&Kind](const FAgentProcessEvent& Event) -> bool { return Event.Kind == Kind; });
		}

		// The key the host sends with an environment reply, or unset when there is no reply.
		TOptional<FString> AgentKey()
		{
			Environment(TEXT("7"));
			const TArray<FAgentProcessEvent> Replies = EventsOfKind(TEXT("environment"));
			return Replies.Num() == 1 ? Replies[0].AgentKey : TOptional<FString>();
		}

		// Declare dependencies before Host so they remain alive during its destructor.
		FFakeWebJavaScriptExecutor Executor;
		FFakeWebJavaScriptDelegateBinder Binder;
		FSimpleMulticastDelegate UnbindDelegate;
		// Stands in for the browser's check of the page it shows now.
		bool bCurrentPageAllowed = true;
		FAgentProcessDelegateOwner AgentProcessDelegateOwner{
			Binder, [this]() -> bool { return bCurrentPageAllowed; }, UnbindDelegate};
		FFakeAgentProcessFactory ProcessFactory;
		TOptional<FString> EditorMcpServers;
		int32 NumFindEditorMcpServersCalls = 0;
		TUniquePtr<FAgentProcessHost> Host;

		// Null if the delegate was not bound.
		UAIAssistantAgentProcessDelegate* PageObject = nullptr;
	};
END_DEFINE_SPEC(FAIAssistantAgentProcessHostTest)


void FAIAssistantAgentProcessHostTest::Define()
{
	Describe(TEXT("Unbind delegate"), [this]() -> void
	{
		It(TEXT("Binds the page object permanently, so navigation cannot leak it"), [this]() -> void
		{
			FHarness Harness;
			const FFakeWebJavaScriptDelegateBinder::BoundObject* Bound =
				Harness.Binder.BoundObjects.Find(UAIAssistantAgentProcessDelegate::Name);
			if (TestNotNull(TEXT("Bound"), Bound))
			{
				TestTrue(TEXT("IsPermanent"), Bound->bIsPermanent);
			}
			TestEqual(TEXT("NumBinds"), Harness.Binder.NumBinds, 1);
		});

		It(TEXT("Unbinds the page object and ends every agent before the host is destroyed"),
			[this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("7"));
			FFakeAgentProcess& Agent = Harness.ProcessFactory.LastLaunched();

			Harness.UnbindDelegate.Broadcast();
			TestFalse(
				TEXT("IsBound"),
				Harness.Binder.BoundObjects.Contains(UAIAssistantAgentProcessDelegate::Name));
			TestEqual(TEXT("NumCloseCalls"), Agent.NumCloseCalls, 1);

			// A page call that arrives after shutdown must not reach the host.
			Harness.Open(TEXT("8"));
			TestEqual(TEXT("NumLaunched"), Harness.ProcessFactory.LaunchedProcesses.Num(), 1);
			Harness.Environment(TEXT("9"));
			TestEqual(
				TEXT("NumEnvironmentEvents"), Harness.EventsOfKind(TEXT("environment")).Num(), 0);

			// Exercise destruction after the explicit shutdown callback has released the binding.
			Harness.Host.Reset();
			TestEqual(TEXT("NumCloseCallsAfterDestruction"), Agent.NumCloseCalls, 1);
		});
	});

	Describe(TEXT("Environment"), [this]() -> void
	{
		It(TEXT("Answers with the project directory and the configured MCP servers"),
			[this]() -> void
		{
			FHarness Harness{ConfiguredMcpServers, /*bConfigureAgent=*/true, EditorMcpServersRawJson};
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Environment(TEXT("7"));

			const TArray<FAgentProcessEvent> Events = Harness.EventsOfKind(TEXT("environment"));
			if (!TestEqual(TEXT("NumEvents"), Events.Num(), 1))
			{
				return;
			}
			TestEqual(TEXT("requestId"), OrEmpty(Events[0].RequestId), TEXT("7"));
			TestEqual(
				TEXT("workingDirectory"),
				OrEmpty(Events[0].WorkingDirectory),
				FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));
			// The page reads this key, and reading it back through the same struct would hide a rename.
			TestTrue(
				TEXT("NamesWorkingDirectory"),
				Harness.Executor.ExecutedJavaScriptText[0].Contains(TEXT("\"workingDirectory\":")));

			// The serializer does not read mcpServers back from its raw array, so inspect the text.
			TestTrue(
				TEXT("CarriesOnlyConfiguredMcpServers"),
				Harness.Executor.ExecutedJavaScriptText[0].Contains(
					TEXT("\"mcpServers\":") + ConfiguredMcpServers));
			// The editor branch logs its descriptor, so configured servers must never reach it.
			TestEqual(TEXT("NumFinderCalls"), Harness.NumFindEditorMcpServersCalls, 0);
		});

		It(TEXT("Names the configured agent by a key that holds no part of its command line"),
			[this]() -> void
		{
			FHarness Harness{
				ConfiguredMcpServers, /*bConfigureAgent=*/true, /*InEditorMcpServers=*/{},
				{TEXT("--agent-argument")}};
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			const FString Key = Harness.AgentKey().Get(FString());
			if (!TestEqual(TEXT("NumReplies"), Harness.Executor.ExecutedJavaScriptText.Num(), 1))
			{
				return;
			}

			TestEqual(TEXT("KeyLength"), Key.Len(), 40);
			const FString& Reply = Harness.Executor.ExecutedJavaScriptText[0];
			// The page reads this key, and reading it back through the same struct would hide a
			// rename.
			TestTrue(TEXT("NamesAgentKey"), Reply.Contains(TEXT("\"agentKey\":\"") + Key));
			TestFalse(TEXT("CarriesCommand"), Reply.Contains(ConfiguredCommand));
			TestFalse(TEXT("CarriesArgument"), Reply.Contains(TEXT("--agent-argument")));
		});

		It(TEXT("Keeps the agent key while the agent stays and changes it with the command line"),
			[this]() -> void
		{
			auto KeyFor = [this](const FString& Command, TArray<FString> Arguments) -> FString
			{
				FHarness Harness{
					ConfiguredMcpServers, /*bConfigureAgent=*/true, /*InEditorMcpServers=*/{},
					MoveTemp(Arguments), Command};
				if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
				{
					return FString();
				}
				const TOptional<FString> Key = Harness.AgentKey();
				TestTrue(TEXT("HasAgentKey"), Key.IsSet());
				return Key.Get(FString());
			};
			const FString Key = KeyFor(ConfiguredCommand, {TEXT("a"), TEXT("b")});

			TestEqual(TEXT("SameAgent"), KeyFor(ConfiguredCommand, {TEXT("a"), TEXT("b")}), Key);
			TestNotEqual(
				TEXT("OtherCommand"), KeyFor(TEXT("other-agent"), {TEXT("a"), TEXT("b")}), Key);
			TestNotEqual(
				TEXT("OtherArguments"), KeyFor(ConfiguredCommand, {TEXT("a"), TEXT("c")}), Key);
			TestNotEqual(TEXT("ArgumentsJoined"), KeyFor(ConfiguredCommand, {TEXT("a b")}), Key);
		});

		It(TEXT("Sends no agent key when no agent is configured"), [this]() -> void
		{
			FHarness Harness{ConfiguredMcpServers, /*bConfigureAgent=*/false};
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			TestFalse(TEXT("HasAgentKey"), Harness.AgentKey().IsSet());
			if (!TestEqual(TEXT("NumReplies"), Harness.Executor.ExecutedJavaScriptText.Num(), 1))
			{
				return;
			}
			TestFalse(
				TEXT("NamesAgentKey"),
				Harness.Executor.ExecutedJavaScriptText[0].Contains(TEXT("agentKey")));
		});

		It(TEXT("Answers with no MCP server when configuration lists none on purpose"),
			[this]() -> void
		{
			FHarness Harness{TEXT("[]"), /*bConfigureAgent=*/true, EditorMcpServersRawJson};
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Environment(TEXT("7"));

			if (!TestEqual(
					TEXT("NumEvents"), Harness.Executor.ExecutedJavaScriptText.Num(), 1))
			{
				return;
			}
			TestTrue(
				TEXT("CarriesEmptyMcpServers"),
				Harness.Executor.ExecutedJavaScriptText[0].Contains(TEXT("\"mcpServers\":[]")));
			TestEqual(TEXT("NumFinderCalls"), Harness.NumFindEditorMcpServersCalls, 0);
		});

		It(TEXT("Answers with the editor's MCP server when configuration names none"),
			[this]() -> void
		{
			FHarness Harness{FString(), /*bConfigureAgent=*/true, EditorMcpServersRawJson};
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			AddExpectedMessage(
				TEXT("given the editor's MCP server"),
				ELogVerbosity::Display, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/1, /*IsRegex=*/false);

			Harness.Environment(TEXT("7"));
			Harness.Environment(TEXT("8"));

			if (!TestEqual(
					TEXT("NumEvents"), Harness.Executor.ExecutedJavaScriptText.Num(), 2))
			{
				return;
			}
			const FString ExpectedMcpServers = TEXT("\"mcpServers\":") + EditorMcpServersRawJson;
			TestTrue(
				TEXT("FirstCarriesEditorMcpServers"),
				Harness.Executor.ExecutedJavaScriptText[0].Contains(ExpectedMcpServers));
			TestTrue(
				TEXT("SecondCarriesEditorMcpServers"),
				Harness.Executor.ExecutedJavaScriptText[1].Contains(ExpectedMcpServers));
		});

		It(TEXT("Answers with an empty list and warns once when the host has no MCP server"),
			[this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			AddExpectedMessage(
				TEXT("has no editor tools"),
				ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/1, /*IsRegex=*/false);

			Harness.Environment(TEXT("7"));
			Harness.Environment(TEXT("8"));

			if (!TestEqual(
					TEXT("NumEvents"), Harness.Executor.ExecutedJavaScriptText.Num(), 2))
			{
				return;
			}
			TestTrue(
				TEXT("FirstCarriesEmptyMcpServers"),
				Harness.Executor.ExecutedJavaScriptText[0].Contains(TEXT("\"mcpServers\":[]")));
			TestTrue(
				TEXT("SecondCarriesEmptyMcpServers"),
				Harness.Executor.ExecutedJavaScriptText[1].Contains(TEXT("\"mcpServers\":[]")));
		});

		It(TEXT("Answers with the editor's MCP server only while it runs, and logs each change"), [this]() -> void
		{
			FHarness Harness{FString(), /*bConfigureAgent=*/true, EditorMcpServersRawJson};
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			AddExpectedMessage(
				TEXT("given the editor's MCP server"),
				ELogVerbosity::Display, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/2, /*IsRegex=*/false);
			AddExpectedMessage(
				TEXT("has no editor tools"),
				ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/1, /*IsRegex=*/false);

			Harness.Environment(TEXT("7"));
			Harness.EditorMcpServers.Reset();
			Harness.Environment(TEXT("8"));
			Harness.Environment(TEXT("9"));
			Harness.EditorMcpServers = EditorMcpServersRawJson;
			Harness.Environment(TEXT("10"));

			const TArray<FString>& Events = Harness.Executor.ExecutedJavaScriptText;
			if (!TestEqual(TEXT("NumEvents"), Events.Num(), 4))
			{
				return;
			}
			const FString ExpectedEditorMcpServers = TEXT("\"mcpServers\":") + EditorMcpServersRawJson;
			const FString ExpectedNoMcpServers = TEXT("\"mcpServers\":[]");
			TestTrue(TEXT("RunningCarriesEditorMcpServers"), Events[0].Contains(ExpectedEditorMcpServers));
			TestTrue(TEXT("StoppedCarriesEmptyMcpServers"), Events[1].Contains(ExpectedNoMcpServers));
			TestTrue(TEXT("StillStoppedCarriesEmptyMcpServers"), Events[2].Contains(ExpectedNoMcpServers));
			TestTrue(TEXT("RestartedCarriesEditorMcpServers"), Events[3].Contains(ExpectedEditorMcpServers));
		});
	});

	Describe(TEXT("Open"), [this]() -> void
	{
		It(TEXT("Pushes opened with the request id for a configured agent"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("7"));

			const TArray<FAgentProcessEvent> Events = Harness.Events();
			if (!TestEqual(TEXT("NumEvents"), Events.Num(), 1))
			{
				return;
			}
			TestEqual(TEXT("kind"), Events[0].Kind, TEXT("opened"));
			TestEqual(TEXT("requestId"), OrEmpty(Events[0].RequestId), TEXT("7"));
			TestTrue(TEXT("HasChannelId"), Events[0].ChannelId.IsSet());
			if (!TestEqual(
					TEXT("NumRequestedCommands"),
					Harness.ProcessFactory.RequestedCommands.Num(), 1))
			{
				return;
			}
			TestEqual(
				TEXT("RequestedCommand"),
				Harness.ProcessFactory.RequestedCommands[0], ConfiguredCommand);
		});

		It(TEXT("Preserves script text in a request ID during JSON serialization"), [this]() -> void
		{
			const FString RequestId(TEXT("\");alert(1);(\"</script>\\"));
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(RequestId);

			const TArray<FAgentProcessEvent> Events = Harness.Events();
			if (!TestEqual(TEXT("NumEvents"), Events.Num(), 1))
			{
				return;
			}
			TestEqual(TEXT("requestId"), OrEmpty(Events[0].RequestId), RequestId);
		});

		It(TEXT("Rejects an open request when no agent is configured"), [this]() -> void
		{
			FHarness Harness{FString(), /*bConfigureAgent=*/false};
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			AddExpectedMessage(
				TEXT("none is configured"),
				ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/1, /*IsRegex=*/false);

			Harness.Open(TEXT("7"));

			TestEqual(
				TEXT("NumRequestedCommands"), Harness.ProcessFactory.RequestedCommands.Num(), 0);

			const TArray<FAgentProcessEvent> Events = Harness.Events();
			if (!TestEqual(TEXT("NumEvents"), Events.Num(), 1))
			{
				return;
			}
			TestEqual(TEXT("kind"), Events[0].Kind, TEXT("error"));
			TestEqual(TEXT("requestId"), OrEmpty(Events[0].RequestId), TEXT("7"));
			TestFalse(TEXT("HasChannelId"), Events[0].ChannelId.IsSet());
			TestTrue(TEXT("HasMessage"), !OrEmpty(Events[0].Message).IsEmpty());
		});

		It(TEXT("Reports launch failure with the request ID and a fixed error message"),
			[this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.ProcessFactory.LaunchError = FString(TEXT("no such executable"));
			AddExpectedMessage(
				TEXT("Could not open the agent"),
				ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/1, /*IsRegex=*/false);

			Harness.Open(TEXT("7"));

			const TArray<FAgentProcessEvent> Events = Harness.Events();
			if (!TestEqual(TEXT("NumEvents"), Events.Num(), 1))
			{
				return;
			}
			TestEqual(TEXT("kind"), Events[0].Kind, TEXT("error"));
			TestEqual(TEXT("requestId"), OrEmpty(Events[0].RequestId), TEXT("7"));
			const FString Message = OrEmpty(Events[0].Message);
			TestFalse(TEXT("MessageIsEmpty"), Message.IsEmpty());
			TestFalse(
				TEXT("MessageHasDetail"), Message.Contains(TEXT("no such executable")));
		});

		It(TEXT("Rejects additional agents at the channel limit until one is closed"),
			[this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			for (int32 Index = 0; Index < FAgentProcessHost::MaxOpenChannels; ++Index)
			{
				Harness.Open(FString::FromInt(Index));
			}
			const TArray<FAgentProcessEvent> OpenEvents = Harness.EventsOfKind(TEXT("opened"));
			if (!TestEqual(
					TEXT("NumOpenEvents"), OpenEvents.Num(), FAgentProcessHost::MaxOpenChannels))
			{
				return;
			}
			AddExpectedMessage(
				TEXT("Refused to open an agent"),
				ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/1, /*IsRegex=*/false);

			Harness.Open(TEXT("over"));

			TestEqual(
				TEXT("NumLaunched"),
				Harness.ProcessFactory.LaunchedProcesses.Num(), FAgentProcessHost::MaxOpenChannels);
			const TArray<FAgentProcessEvent> ErrorEvents = Harness.EventsOfKind(TEXT("error"));
			if (!TestEqual(TEXT("NumErrorEvents"), ErrorEvents.Num(), 1))
			{
				return;
			}
			TestEqual(TEXT("requestId"), OrEmpty(ErrorEvents[0].RequestId), TEXT("over"));
			TestFalse(TEXT("HasChannelId"), ErrorEvents[0].ChannelId.IsSet());

			Harness.Close(OrEmpty(OpenEvents[0].ChannelId));
			Harness.Open(TEXT("after close"));
			const TArray<FAgentProcessEvent> Reopened = Harness.EventsOfKind(TEXT("opened"));
			if (!TestEqual(TEXT("NumOpenEventsAfterClose"), Reopened.Num(),
					FAgentProcessHost::MaxOpenChannels + 1))
			{
				return;
			}
			TestEqual(
				TEXT("requestIdAfterClose"), OrEmpty(Reopened.Last().RequestId), TEXT("after close"));
		});
	});

	Describe(TEXT("Write"), [this]() -> void
	{
		It(TEXT("Reaches the agent byte for byte"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("7"));
			const TArray<FAgentProcessEvent> Events = Harness.Events();
			if (!TestEqual(TEXT("NumEvents"), Events.Num(), 1))
			{
				return;
			}

			Harness.Write(
				OrEmpty(Events[0].ChannelId),
				FString(TEXT("a")) + FString::Chr(static_cast<TCHAR>(MultiByteCharacter)) + TEXT("b"));

			const TArray<uint8>& WrittenBytes = Harness.ProcessFactory.LastLaunched().WrittenBytes;
			const TArray<uint8> ExpectedBytes = {
				uint8('a'),
				MultiByteCharacterFirstByte,
				MultiByteCharacterSecondByte,
				MultiByteCharacterThirdByte,
				uint8('b') };
			TestTrue(TEXT("WrittenBytes"), WrittenBytes == ExpectedBytes);
		});

		It(TEXT("Ignores channel ids the page was not given"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("7"));
			Harness.Open(TEXT("8"));
			const TArray<FAgentProcessEvent> Events = Harness.EventsOfKind(TEXT("opened"));
			if (!TestEqual(TEXT("NumOpenEvents"), Events.Num(), 2))
			{
				return;
			}
			TestNotEqual(
				TEXT("DistinctChannelIds"),
				OrEmpty(Events[0].ChannelId), OrEmpty(Events[1].ChannelId));

			for (const TCHAR* GuessedChannelId : {TEXT(""), TEXT("0"), TEXT("1"), TEXT("2")})
			{
				Harness.Write(GuessedChannelId, TEXT("guessed"));
			}
			for (const TSharedRef<FFakeAgentProcess>& Agent :
				Harness.ProcessFactory.LaunchedProcesses)
			{
				TestTrue(TEXT("WrittenBytes"), Agent->WrittenBytes.IsEmpty());
			}
		});
	});

	Describe(TEXT("FlushOutput"), [this]() -> void
	{
		It(TEXT("Delivers bytes that are not text unchanged"), [this]() -> void
		{
			// Cover NUL, invalid UTF-8, and an incomplete multi-byte character.
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("7"));
			const TArray<uint8> Produced{
				'a', 0x00, 0xFF, MultiByteCharacterFirstByte, MultiByteCharacterSecondByte};
			Harness.ProcessFactory.LastLaunched().PushOutput(Produced);

			Harness.Host->FlushOutput();

			const TArray<FAgentProcessEvent> OutputEvents = Harness.EventsOfKind(TEXT("output"));
			if (!TestEqual(TEXT("NumOutputEvents"), OutputEvents.Num(), 1))
			{
				return;
			}
			TArray<uint8> Delivered;
			TestTrue(
				TEXT("Decoded"), FBase64::Decode(OrEmpty(OutputEvents[0].Base64), Delivered));
			TestTrue(TEXT("Unchanged"), Delivered == Produced);
		});

		It(TEXT("Delivers output produced several times as one event"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("7"));

			FFakeAgentProcess& Agent = Harness.ProcessFactory.LastLaunched();
			Agent.PushOutputText(TEXT("one"));
			Agent.PushOutputText(TEXT("two"));
			Agent.PushOutputText(TEXT("three"));
			Harness.Host->FlushOutput();

			TestEqual(
				TEXT("NumExecuteJavaScriptCalls"), Harness.Executor.ExecutedJavaScriptText.Num(), 2);
			const TArray<FAgentProcessEvent> OutputEvents = Harness.EventsOfKind(TEXT("output"));
			if (!TestEqual(TEXT("NumOutputEvents"), OutputEvents.Num(), 1))
			{
				return;
			}
			TestEqual(TEXT("base64"), DecodedOutput(OutputEvents[0]), TEXT("onetwothree"));

			Harness.Host->FlushOutput();
			TestEqual(
				TEXT("NumExecuteJavaScriptCallsAfterIdleFlush"),
				Harness.Executor.ExecutedJavaScriptText.Num(), 2);
		});

		It(TEXT("Delivers no more than the per-flush cap at once, and the rest in order"),
			[this]() -> void
		{
			// Distinct bytes per block make reordering across flushes observable.
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("7"));
			const int32 NumBlocks = 3;
			FString Produced;
			for (int32 Block = 0; Block < NumBlocks; ++Block)
			{
				Produced += FString::ChrN(
					FAgentProcessHost::MaxOutputBytesPerFlush,
					static_cast<TCHAR>(TEXT('a') + Block));
			}
			FFakeAgentProcess& Agent = Harness.ProcessFactory.LastLaunched();
			Agent.PushOutputText(Produced);
			Agent.PushExit(3);

			Harness.Host->FlushOutput();
			TestEqual(
				TEXT("NumOutputEventsAfterOneFlush"),
				Harness.EventsOfKind(TEXT("output")).Num(),
				1);
			TestEqual(
				TEXT("NumExitedEventsAfterOneFlush"),
				Harness.EventsOfKind(TEXT("exited")).Num(),
				0);
			for (int32 Flush = 1; Flush < NumBlocks; ++Flush)
			{
				Harness.Host->FlushOutput();
			}

			FString Delivered;
			for (const FAgentProcessEvent& Event : Harness.EventsOfKind(TEXT("output")))
			{
				const FString Text = DecodedOutput(Event);
				TestEqual(
					TEXT("NumBytesInEvent"), Text.Len(), FAgentProcessHost::MaxOutputBytesPerFlush);
				Delivered += Text;
			}
			TestTrue(TEXT("InOrder"), Delivered == Produced);
			const TArray<FAgentProcessEvent> Events = Harness.Events();
			TestEqual(TEXT("LastKind"), Events.Last().Kind, TEXT("exited"));
		});

		It(TEXT("Pushes exited with the return code and drops the channel"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("7"));
			const TArray<FAgentProcessEvent> OpenEvents = Harness.Events();
			if (!TestEqual(TEXT("NumOpenEvents"), OpenEvents.Num(), 1))
			{
				return;
			}
			const FString ChannelId = OrEmpty(OpenEvents[0].ChannelId);

			FFakeAgentProcess& Agent = Harness.ProcessFactory.LastLaunched();
			Agent.PushOutputText(TEXT("last words"));
			Agent.PushExit(3);
			Harness.Host->FlushOutput();

			// Compare JSON text because the page reads these field names.
			const TArray<FString> EventJsons = Harness.EventJsons();
			if (!TestEqual(TEXT("NumEvents"), EventJsons.Num(), 3))
			{
				return;
			}
			TestEqual(
				TEXT("Output"),
				EventJsons[1],
				FString::Printf(
					TEXT("{\"kind\":\"output\",\"channelId\":\"%s\",\"base64\":\"bGFzdCB3b3Jkcw==\"}"),
					*ChannelId));
			TestEqual(
				TEXT("Exited"),
				EventJsons[2],
				FString::Printf(
					TEXT("{\"kind\":\"exited\",\"channelId\":\"%s\",\"code\":3}"), *ChannelId));

			Harness.Write(ChannelId, TEXT("too late"));
			TestTrue(TEXT("WrittenAfterExit"), Agent.WrittenBytes.IsEmpty());

			Agent.PushOutputText(TEXT("ignored"));
			Harness.Host->FlushOutput();
			TestEqual(TEXT("NumEventsAfterExit"), Harness.Events().Num(), 3);
		});

		It(TEXT("Pushes exited with the agent's last standard error lines"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("7"));
			const TArray<FAgentProcessEvent> OpenEvents = Harness.Events();
			if (!TestEqual(TEXT("NumOpenEvents"), OpenEvents.Num(), 1))
			{
				return;
			}

			FFakeAgentProcess& Agent = Harness.ProcessFactory.LastLaunched();
			Agent.StandardErrorTail = TEXT("Error: \"node\" is missing\nat start");
			Agent.PushExit(1);
			Harness.Host->FlushOutput();

			// Compare JSON text because the page reads this field name, and the lines reach the
			// page inside JavaScript source.
			const TArray<FString> EventJsons = Harness.EventJsons();
			if (!TestEqual(TEXT("NumEvents"), EventJsons.Num(), 2))
			{
				return;
			}
			TestEqualSensitive(
				TEXT("Exited"),
				EventJsons[1],
				FString::Printf(
					TEXT("{\"kind\":\"exited\",\"channelId\":\"%s\",\"code\":1,")
					TEXT("\"stderr\":\"Error: \\\"node\\\" is missing\\nat start\"}"),
					*OrEmpty(OpenEvents[0].ChannelId)));
		});

		It(TEXT("Delivers every open agent's output in one flush"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("7"));
			Harness.Open(TEXT("8"));
			const TArray<FAgentProcessEvent> OpenEvents = Harness.Events();
			if (!TestEqual(TEXT("NumOpenEvents"), OpenEvents.Num(), 2))
			{
				return;
			}
			Harness.ProcessFactory.LaunchedProcesses[0]->PushOutputText(TEXT("first"));
			Harness.ProcessFactory.LaunchedProcesses[1]->PushOutputText(TEXT("second"));

			Harness.Host->FlushOutput();

			TMap<FString, FString> OutputByChannel;
			for (const FAgentProcessEvent& Event : Harness.EventsOfKind(TEXT("output")))
			{
				OutputByChannel.Add(OrEmpty(Event.ChannelId), DecodedOutput(Event));
			}
			TestEqual(TEXT("NumChannelsWithOutput"), OutputByChannel.Num(), 2);
			TestEqual(
				TEXT("First"),
				OutputByChannel.FindRef(OrEmpty(OpenEvents[0].ChannelId)),
				TEXT("first"));
			TestEqual(
				TEXT("Second"),
				OutputByChannel.FindRef(OrEmpty(OpenEvents[1].ChannelId)),
				TEXT("second"));
		});

		It(TEXT("Flushes on the core ticker until the host is destroyed"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("7"));
			FFakeAgentProcess& Agent = Harness.ProcessFactory.LastLaunched();
			for (const TCHAR* Text : {TEXT("one"), TEXT("two")})
			{
				Agent.PushOutputText(Text);
				FTSTicker::GetCoreTicker().Tick(1.0f);
			}
			TestEqual(TEXT("NumOutputEvents"), Harness.EventsOfKind(TEXT("output")).Num(), 2);

			Harness.Host.Reset();
			Agent.PushOutputText(TEXT("after destruction"));
			FTSTicker::GetCoreTicker().Tick(1.0f);
			TestEqual(
				TEXT("NumOutputEventsAfterDestruction"),
				Harness.EventsOfKind(TEXT("output")).Num(),
				2);
		});
	});

	Describe(TEXT("Close"), [this]() -> void
	{
		It(TEXT("Ends the agent and delivers nothing further"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("7"));
			const TArray<FAgentProcessEvent> OpenEvents = Harness.Events();
			if (!TestEqual(TEXT("NumOpenEvents"), OpenEvents.Num(), 1))
			{
				return;
			}

			FFakeAgentProcess& Agent = Harness.ProcessFactory.LastLaunched();
			Harness.Close(OrEmpty(OpenEvents[0].ChannelId));
			TestEqual(TEXT("NumCloseCalls"), Agent.NumCloseCalls, 1);

			Agent.PushOutputText(TEXT("ignored"));
			Agent.PushExit(0);
			Harness.Host->FlushOutput();
			TestEqual(TEXT("NumEventsAfterClose"), Harness.Events().Num(), 1);
		});
	});

	Describe(TEXT("CloseAllChannels"), [this]() -> void
	{
		It(TEXT("Ends every agent, reports nothing, and keeps the page able to open another"),
			[this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("7"));
			Harness.Open(TEXT("8"));
			if (!TestEqual(
					TEXT("NumLaunched"), Harness.ProcessFactory.LaunchedProcesses.Num(), 2))
			{
				return;
			}
			FFakeAgentProcess& First = Harness.ProcessFactory.LaunchedProcesses[0].Get();
			FFakeAgentProcess& Second = Harness.ProcessFactory.LaunchedProcesses[1].Get();

			Harness.Host->CloseAllChannels();
			TestEqual(TEXT("NumCloseCalls[0]"), First.NumCloseCalls, 1);
			TestEqual(TEXT("NumCloseCalls[1]"), Second.NumCloseCalls, 1);

			First.PushOutputText(TEXT("ignored"));
			First.PushExit(0);
			Harness.Host->FlushOutput();
			TestEqual(TEXT("NumEventsAfterCloseAll"), Harness.Events().Num(), 2);

			Harness.Open(TEXT("9"));
			const TArray<FAgentProcessEvent> OpenEvents = Harness.EventsOfKind(TEXT("opened"));
			if (!TestEqual(TEXT("NumOpenEvents"), OpenEvents.Num(), 3))
			{
				return;
			}
			TestEqual(TEXT("requestId[2]"), OrEmpty(OpenEvents[2].RequestId), TEXT("9"));
			TestEqual(
				TEXT("NumCloseCallsOnNewAgent"),
				Harness.ProcessFactory.LastLaunched().NumCloseCalls, 0);
		});
	});

	Describe(TEXT("Current page"), [this]() -> void
	{
		It(TEXT("Ignores page calls while the browser shows a page that may not use agents"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.bCurrentPageAllowed = false;
			Harness.Open(TEXT("1"));
			Harness.Environment(TEXT("2"));
			Harness.Write(TEXT("channel"), TEXT("ignored"));
			Harness.Close(TEXT("channel"));
			TestEqual(
				TEXT("NumRequestedCommands"), Harness.ProcessFactory.RequestedCommands.Num(), 0);
			TestEqual(TEXT("NumEvents"), Harness.Events().Num(), 0);
			TestTrue(
				TEXT("IsBound"),
				Harness.Binder.BoundObjects.Contains(UAIAssistantAgentProcessDelegate::Name));
			TestEqual(TEXT("NumUnbinds"), Harness.Binder.NumUnbinds, 0);
		});

		It(TEXT("Answers the first page calls on an allowed page without waiting for its load"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			AddExpectedMessage(
				TEXT("has no editor tools"),
				ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/1, /*IsRegex=*/false);
			// Nothing tells the host that the page has loaded before the page calls.
			Harness.Environment(TEXT("1"));
			Harness.Open(TEXT("2"));
			TestEqual(
				TEXT("NumEnvironmentEvents"), Harness.EventsOfKind(TEXT("environment")).Num(), 1);
			TestEqual(TEXT("NumOpenedEvents"), Harness.EventsOfKind(TEXT("opened")).Num(), 1);
		});

		It(TEXT("Answers page calls once the browser shows an allowed page"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			AddExpectedMessage(
				TEXT("has no editor tools"),
				ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/1, /*IsRegex=*/false);
			Harness.bCurrentPageAllowed = false;
			Harness.Environment(TEXT("1"));
			TestEqual(TEXT("NumEventsWhileNotAllowed"), Harness.Events().Num(), 0);

			Harness.bCurrentPageAllowed = true;
			Harness.Environment(TEXT("2"));
			const TArray<FAgentProcessEvent> Replies = Harness.EventsOfKind(TEXT("environment"));
			if (TestEqual(TEXT("NumEnvironmentEvents"), Replies.Num(), 1))
			{
				TestEqual(TEXT("requestId"), OrEmpty(Replies[0].RequestId), TEXT("2"));
			}
		});

		It(TEXT("Ends agents instead of sending their output to a page that may not use agents"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("1"));
			if (!TestEqual(TEXT("NumLaunched"), Harness.ProcessFactory.LaunchedProcesses.Num(), 1))
			{
				return;
			}
			FFakeAgentProcess& Agent = Harness.ProcessFactory.LastLaunched();
			Agent.PushOutput({'o', 'k'});

			// A redirect replaces the page, and its scripts run before its load completes.
			Harness.bCurrentPageAllowed = false;
			Harness.Host->FlushOutput();
			TestEqual(TEXT("NumOutputEvents"), Harness.EventsOfKind(TEXT("output")).Num(), 0);
			TestEqual(TEXT("NumCloseCalls"), Agent.NumCloseCalls, 1);
		});

		It(TEXT("Ignores page calls once the page changes without a navigation callback"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("1"));
			const TArray<FAgentProcessEvent> OpenEvents = Harness.EventsOfKind(TEXT("opened"));
			if (!TestEqual(TEXT("NumOpenedEvents"), OpenEvents.Num(), 1))
			{
				return;
			}
			const FString ChannelId = OrEmpty(OpenEvents[0].ChannelId);
			FFakeAgentProcess& Agent = Harness.ProcessFactory.LastLaunched();

			// A redirect replaces the page, and only the browser's current URL shows it.
			Harness.bCurrentPageAllowed = false;
			Harness.Environment(TEXT("2"));
			Harness.Open(TEXT("3"));
			Harness.Write(ChannelId, TEXT("ignored"));
			Harness.Close(ChannelId);
			TestEqual(
				TEXT("NumEnvironmentEvents"), Harness.EventsOfKind(TEXT("environment")).Num(), 0);
			TestEqual(TEXT("NumLaunched"), Harness.ProcessFactory.LaunchedProcesses.Num(), 1);
			TestTrue(TEXT("WrittenBytes"), Agent.WrittenBytes.IsEmpty());
			TestEqual(TEXT("NumCloseCalls"), Agent.NumCloseCalls, 0);
		});
	});

	Describe(TEXT("Shared page object"), [this]() -> void
	{
		It(TEXT("Leaves the page object bound and inert when the host is destroyed"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Host.Reset();
			TestTrue(
				TEXT("IsBound"),
				Harness.Binder.BoundObjects.Contains(UAIAssistantAgentProcessDelegate::Name));
			TestEqual(TEXT("NumUnbinds"), Harness.Binder.NumUnbinds, 0);

			Harness.Open(TEXT("1"));
			Harness.Environment(TEXT("2"));
			Harness.Write(TEXT("channel"), TEXT("ignored"));
			Harness.Close(TEXT("channel"));
			TestEqual(
				TEXT("NumRequestedCommands"), Harness.ProcessFactory.RequestedCommands.Num(), 0);
			TestEqual(TEXT("NumEvents"), Harness.Events().Num(), 0);
		});

		It(TEXT("Attaches a new host to the same page object"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Host.Reset();
			Harness.Host = Harness.CreateHost();
			const FFakeWebJavaScriptDelegateBinder::BoundObject* Bound =
				Harness.Binder.BoundObjects.Find(UAIAssistantAgentProcessDelegate::Name);
			if (!TestNotNull(TEXT("Bound"), Bound))
			{
				return;
			}
			TestTrue(TEXT("SameObject"), Bound->Object.Get() == Harness.PageObject);
			TestEqual(TEXT("NumBinds"), Harness.Binder.NumBinds, 1);

			Harness.Open(TEXT("1"));
			TestEqual(TEXT("NumLaunched"), Harness.ProcessFactory.LaunchedProcesses.Num(), 1);
		});

		It(TEXT("Keeps the newer host attached when an older host is destroyed"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			TUniquePtr<FAgentProcessHost> NextHost = Harness.CreateHost();
			Harness.Host.Reset();

			Harness.Open(TEXT("1"));
			TestEqual(TEXT("NumLaunched"), Harness.ProcessFactory.LaunchedProcesses.Num(), 1);
			TestEqual(TEXT("NumOpenedEvents"), Harness.EventsOfKind(TEXT("opened")).Num(), 1);
		});

		It(TEXT("Ends an older host's agents once a newer host attaches"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("1"));
			if (!TestEqual(TEXT("NumLaunched"), Harness.ProcessFactory.LaunchedProcesses.Num(), 1))
			{
				return;
			}
			FFakeAgentProcess& Agent = Harness.ProcessFactory.LastLaunched();
			Agent.PushOutput({'o', 'k'});

			// The page's writes and closes now reach only the newer host.
			TUniquePtr<FAgentProcessHost> NextHost = Harness.CreateHost();
			Harness.Host->FlushOutput();
			TestEqual(TEXT("NumOutputEvents"), Harness.EventsOfKind(TEXT("output")).Num(), 0);
			TestEqual(TEXT("NumCloseCalls"), Agent.NumCloseCalls, 1);
		});
	});

	Describe(TEXT("SetConfig"), [this]() -> void
	{
		It(TEXT("Ends the previous agent's channels and starts and names the new agent"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			// Each agent's first environment request warns once, and the switch starts a new agent.
			AddExpectedMessage(
				TEXT("has no editor tools"),
				ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains,
				/*Occurrences=*/2, /*IsRegex=*/false);
			const TOptional<FString> PreviousKey = Harness.AgentKey();
			Harness.Open(TEXT("8"));
			FFakeAgentProcess& PreviousAgent = Harness.ProcessFactory.LastLaunched();

			FConfig Config;
			Config.Agent.Emplace().Command = TEXT("run-other-agent");
			Harness.Host->SetConfig(MoveTemp(Config));
			TestEqual(TEXT("NumCloseCalls"), PreviousAgent.NumCloseCalls, 1);
			// The page stays, so it must learn that its channel ended.
			TestEqual(TEXT("NumExited"), Harness.EventsOfKind(TEXT("exited")).Num(), 1);
			TestTrue(
				TEXT("IsBound"),
				Harness.Binder.BoundObjects.Contains(UAIAssistantAgentProcessDelegate::Name));

			Harness.Executor.ExecutedJavaScriptText.Reset();
			const TOptional<FString> NextKey = Harness.AgentKey();
			TestTrue(TEXT("HasAgentKey"), NextKey.IsSet());
			TestNotEqual(TEXT("AgentKey"), NextKey.Get(FString()), PreviousKey.Get(FString()));

			Harness.Open(TEXT("9"));
			if (TestEqual(
					TEXT("NumRequestedCommands"), Harness.ProcessFactory.RequestedCommands.Num(), 2))
			{
				TestEqual(
					TEXT("RequestedCommands[1]"), Harness.ProcessFactory.RequestedCommands[1],
					FString(TEXT("run-other-agent")));
			}
		});

		It(TEXT("Sends all output of an agent that has exited and its exit code"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("8"));
			FFakeAgentProcess& PreviousAgent = Harness.ProcessFactory.LastLaunched();
			TArray<uint8> Output;
			Output.Init('x', FAgentProcessHost::MaxOutputBytesPerFlush + 1);
			PreviousAgent.PushOutput(Output);
			PreviousAgent.PushExit(3);

			FConfig Config;
			Config.Agent.Emplace().Command = TEXT("run-other-agent");
			Harness.Host->SetConfig(MoveTemp(Config));
			int32 NumOutputBytes = 0;
			for (const FAgentProcessEvent& Event : Harness.EventsOfKind(TEXT("output")))
			{
				TArray<uint8> Bytes;
				if (TestTrue(TEXT("Decodes"), FBase64::Decode(Event.Base64.Get(FString()), Bytes)))
				{
					TestFalse(TEXT("OnlyAgentOutput"), Bytes.ContainsByPredicate([](uint8 Byte) { return Byte != 'x'; }));
					NumOutputBytes += Bytes.Num();
				}
			}
			TestEqual(TEXT("NumOutputBytes"), NumOutputBytes, Output.Num());
			const TArray<FAgentProcessEvent> Exits = Harness.EventsOfKind(TEXT("exited"));
			if (TestEqual(TEXT("NumExited"), Exits.Num(), 1))
			{
				TestEqual(TEXT("ExitCode"), Exits[0].Code.Get(0), 3);
			}
		});

		It(TEXT("Shares the limited output between agents that keep writing"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("7"));
			Harness.Open(TEXT("8"));
			const TArray<FAgentProcessEvent> OpenEvents = Harness.EventsOfKind(TEXT("opened"));
			if (!TestEqual(TEXT("NumLaunched"), Harness.ProcessFactory.LaunchedProcesses.Num(), 2)
				|| !TestEqual(TEXT("NumOpenEvents"), OpenEvents.Num(), 2))
			{
				return;
			}
			const FString FirstChannelId = OrEmpty(OpenEvents[0].ChannelId);
			const FString SecondChannelId = OrEmpty(OpenEvents[1].ChannelId);
			// More output than the limit, from each agent.
			TArray<uint8> Output;
			Output.Init('x', 2 * FAgentProcessHost::MaxOutputBytesWhenEndingChannels);
			Harness.ProcessFactory.LaunchedProcesses[0].Get().PushOutput(Output);
			Harness.ProcessFactory.LaunchedProcesses[1].Get().PushOutput(Output);

			FConfig Config;
			Config.Agent.Emplace().Command = TEXT("run-other-agent");
			Harness.Host->SetConfig(MoveTemp(Config));
			TMap<FString, int32> NumOutputBytesByChannel;
			for (const FAgentProcessEvent& Event : Harness.EventsOfKind(TEXT("output")))
			{
				TArray<uint8> Bytes;
				if (TestTrue(TEXT("Decodes"), FBase64::Decode(Event.Base64.Get(FString()), Bytes)))
				{
					NumOutputBytesByChannel.FindOrAdd(OrEmpty(Event.ChannelId)) += Bytes.Num();
				}
			}
			TestTrue(TEXT("SendsFirstAgentOutput"), NumOutputBytesByChannel.FindRef(FirstChannelId) > 0);
			TestTrue(TEXT("SendsSecondAgentOutput"), NumOutputBytesByChannel.FindRef(SecondChannelId) > 0);
			TestEqual(
				TEXT("NumOutputBytes"),
				NumOutputBytesByChannel.FindRef(FirstChannelId) + NumOutputBytesByChannel.FindRef(SecondChannelId),
				FAgentProcessHost::MaxOutputBytesWhenEndingChannels);
			TestEqual(TEXT("NumExited"), Harness.EventsOfKind(TEXT("exited")).Num(), 2);
		});

		It(TEXT("Reports an exited agent as switched away when its output passes the limit"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("8"));
			FFakeAgentProcess& PreviousAgent = Harness.ProcessFactory.LastLaunched();
			TArray<uint8> Output;
			Output.Init('x', 2 * FAgentProcessHost::MaxOutputBytesWhenEndingChannels);
			PreviousAgent.PushOutput(Output);
			PreviousAgent.PushExit(3);

			FConfig Config;
			Config.Agent.Emplace().Command = TEXT("run-other-agent");
			Harness.Host->SetConfig(MoveTemp(Config));
			TestEqual(TEXT("NumCloseCalls"), PreviousAgent.NumCloseCalls, 1);
			const TArray<FAgentProcessEvent> Exits = Harness.EventsOfKind(TEXT("exited"));
			if (TestEqual(TEXT("NumExited"), Exits.Num(), 1))
			{
				TestEqual(TEXT("ExitCode"), Exits[0].Code.Get(0), FAgentProcessHost::SwitchedAwayExitCode);
			}
		});

		It(TEXT("Sends an exited agent's output and exit code beside many idle agents"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			for (int32 Index = 0; Index < FAgentProcessHost::MaxOpenChannels; ++Index)
			{
				Harness.Open(FString::FromInt(Index));
			}
			if (!TestEqual(
					TEXT("NumLaunched"), Harness.ProcessFactory.LaunchedProcesses.Num(), FAgentProcessHost::MaxOpenChannels))
			{
				return;
			}
			// The first channel read, so the idle channels read after it must not end the reads early.
			FFakeAgentProcess& Exited = Harness.ProcessFactory.LaunchedProcesses[0].Get();
			TArray<uint8> Output;
			Output.Init('x', 2 * FAgentProcessHost::MaxOutputBytesPerFlush);
			Exited.PushOutput(Output);
			Exited.PushExit(4);

			FConfig Config;
			Config.Agent.Emplace().Command = TEXT("run-other-agent");
			Harness.Host->SetConfig(MoveTemp(Config));
			int32 NumOutputBytes = 0;
			for (const FAgentProcessEvent& Event : Harness.EventsOfKind(TEXT("output")))
			{
				TArray<uint8> Bytes;
				if (TestTrue(TEXT("Decodes"), FBase64::Decode(Event.Base64.Get(FString()), Bytes)))
				{
					NumOutputBytes += Bytes.Num();
				}
			}
			TestEqual(TEXT("NumOutputBytes"), NumOutputBytes, Output.Num());
			const TArray<FAgentProcessEvent> Exits = Harness.EventsOfKind(TEXT("exited"));
			TestEqual(TEXT("NumExited"), Exits.Num(), FAgentProcessHost::MaxOpenChannels);
			TestTrue(
				TEXT("ReportsTheExitCode"),
				Exits.ContainsByPredicate([](const FAgentProcessEvent& Event) { return Event.Code.Get(0) == 4; }));
		});

		It(TEXT("Sends standard error on an agent switch only for an agent that had exited"), [this]() -> void
		{
			FHarness Harness;
			if (!TestNotNull(TEXT("PageObject"), Harness.PageObject))
			{
				return;
			}
			Harness.Open(TEXT("8"));
			FFakeAgentProcess& ExitedAgent = Harness.ProcessFactory.LastLaunched();
			ExitedAgent.StandardErrorTail = TEXT("crashed");
			ExitedAgent.PushExit(3);
			Harness.Open(TEXT("9"));
			Harness.ProcessFactory.LastLaunched().StandardErrorTail = TEXT("still starting");

			FConfig Config;
			Config.Agent.Emplace().Command = TEXT("run-other-agent");
			Harness.Host->SetConfig(MoveTemp(Config));

			const TArray<FAgentProcessEvent> Exits = Harness.EventsOfKind(TEXT("exited"));
			TestEqual(TEXT("NumExited"), Exits.Num(), 2);
			const FAgentProcessEvent* Exited = Exits.FindByPredicate(
				[](const FAgentProcessEvent& Event) { return Event.Code.Get(0) == 3; });
			const FAgentProcessEvent* SwitchedAway = Exits.FindByPredicate(
				[](const FAgentProcessEvent& Event)
				{
					return Event.Code.Get(0) == FAgentProcessHost::SwitchedAwayExitCode;
				});
			if (TestNotNull(TEXT("Exited"), Exited) && TestNotNull(TEXT("SwitchedAway"), SwitchedAway))
			{
				TestEqual(TEXT("ExitedStderr"), OrEmpty(Exited->Stderr), TEXT("crashed"));
				TestFalse(TEXT("SwitchedAwayHasStderr"), SwitchedAway->Stderr.IsSet());
			}
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
