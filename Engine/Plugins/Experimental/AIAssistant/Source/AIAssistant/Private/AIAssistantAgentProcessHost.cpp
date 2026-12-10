// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantAgentProcessHost.h"

#include "Containers/StringConv.h"
#include "Containers/Utf8String.h"
#include "Misc/Base64.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Object.h"

#include "AIAssistantAgentProcessDelegate.h"
#include "AIAssistantLog.h"
#include "AIAssistantWebApi.h"

namespace UE::AIAssistant
{
	namespace
	{
		const FString OpenedKind(TEXT("opened"));
		const FString OutputKind(TEXT("output"));
		const FString ExitedKind(TEXT("exited"));
		const FString ErrorKind(TEXT("error"));
		const FString EnvironmentKind(TEXT("environment"));
		const FString NoMcpServers(TEXT("[]"));
		// Batch output on the game-thread ticker to reduce calls across the browser bridge.
		const float FlushIntervalInSeconds = 0.016f;

		// Return the agent's last standard error lines for an "exited" event, or unset when the
		// agent wrote none.
		TOptional<FString> FindStandardErrorTail(const IAgentProcess& Process)
		{
			FString StandardErrorTail = Process.GetStandardErrorTail();
			if (StandardErrorTail.IsEmpty())
			{
				return {};
			}
			return StandardErrorTail;
		}
	}

	const int32 FAgentProcessHost::MaxOutputBytesPerFlush = 256 * 1024;
	const int32 FAgentProcessHost::MaxOutputBytesWhenEndingChannels = 4 * 1024 * 1024;
	const int32 FAgentProcessHost::SwitchedAwayExitCode = -1;
	const int32 FAgentProcessHost::MaxOpenChannels = 16;
	const FString FAgentProcessHost::OnAgentProcessEventFunctionName(
		TEXT("onAgentProcessEvent"));

	FAgentProcessHost::FAgentProcessHost(
		IWebJavaScriptExecutor& InWebJavaScriptExecutor,
		UAIAssistantAgentProcessDelegate& InAgentProcessDelegate,
		FConfig InConfig,
		FAgentProcessFactory InProcessFactory,
		FSimpleMulticastDelegate& UnbindDelegate,
		FEditorMcpServersFinder InFindEditorMcpServers) :
		WebJavaScriptExecutor(InWebJavaScriptExecutor),
		Config(MoveTemp(InConfig)),
		ProcessFactory(MoveTemp(InProcessFactory)),
		FindEditorMcpServers(MoveTemp(InFindEditorMcpServers)),
		AgentProcessDelegate(&InAgentProcessDelegate)
	{
		UAIAssistantAgentProcessDelegate::FHandlers Handlers;
		Handlers.OnEnvironment =
			[this](const FString& RequestId) -> void
			{
				HandleEnvironment(RequestId);
			};
		Handlers.OnOpen =
			[this](const FString& RequestId) -> void
			{
				HandleOpen(RequestId);
			};
		Handlers.OnWrite =
			[this](const FString& ChannelId, const FString& Payload) -> void
			{
				HandleWrite(ChannelId, Payload);
			};
		Handlers.OnClose =
			[this](const FString& ChannelId) -> void
			{
				HandleClose(ChannelId);
			};
		// The page object decides on each call whether the page the browser shows may use agents.
		AgentProcessDelegateAttachment = InAgentProcessDelegate.Attach(MoveTemp(Handlers));
		UnbindDelegateHandle = UE::ToolsetRegistry::FDelegateHandleRaii::Create(
			UnbindDelegate, UnbindDelegate.AddRaw(this, &FAgentProcessHost::Shutdown));

		FlushTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
			TEXT("AI assistant agent output"),
			FlushIntervalInSeconds,
			[this](float UnusedDeltaTime) -> bool
			{
				FlushOutput();
				return true;
			});
	}

	FAgentProcessHost::~FAgentProcessHost()
	{
		Shutdown();
	}

	void FAgentProcessHost::Shutdown()
	{
		FTSTicker::GetCoreTicker().RemoveTicker(FlushTickerHandle);
		FlushTickerHandle.Reset();
		// Clear page callbacks before closing channels so they cannot call this host during shutdown.
		// The page object stays bound to the browser window, inert until another host attaches.
		if (UAIAssistantAgentProcessDelegate* Delegate = AgentProcessDelegate.Get())
		{
			Delegate->Detach(AgentProcessDelegateAttachment);
		}
		AgentProcessDelegate.Reset();
		CloseAllChannels();
	}

	void FAgentProcessHost::CloseAllChannels()
	{
		for (TPair<FString, TSharedRef<IAgentProcess>>& Channel : ChannelsById)
		{
			Channel.Value->Close();
		}
		ChannelsById.Empty();
	}

	void FAgentProcessHost::EndAllChannels()
	{
		// Output goes to whatever page the browser shows, so a page that is no longer allowed gets
		// nothing, as in FlushOutput.
		const UAIAssistantAgentProcessDelegate* Delegate = AgentProcessDelegate.Get();
		if (!Delegate || !Delegate->IsAttached(AgentProcessDelegateAttachment)
			|| !Delegate->IsShowingAllowedPage())
		{
			CloseAllChannels();
			return;
		}
		// The page's channels run an agent the user has switched away from. The page stays, so tell
		// it each channel ended, or it would keep writing to channels that are gone.
		// Send what the agents already wrote, which can take more than one read. An agent that has
		// exited reports its exit code only once its output is read. The output is limited across all
		// channels, and the channels take turns, so one agent that keeps writing cannot take what
		// another needs. A read that returns nothing costs nothing.
		struct FEndingChannel
		{
			FString Id;
			TSharedRef<IAgentProcess> Process;
			TOptional<int32> ExitCode;
			bool bHasMoreOutput = true;
		};
		TArray<FEndingChannel> EndingChannels;
		EndingChannels.Reserve(ChannelsById.Num());
		for (TPair<FString, TSharedRef<IAgentProcess>>& Channel : ChannelsById)
		{
			EndingChannels.Add(FEndingChannel{Channel.Key, Channel.Value});
		}
		int32 NumBytesLeft = MaxOutputBytesWhenEndingChannels;
		bool bAnyHasMoreOutput = !EndingChannels.IsEmpty();
		while (bAnyHasMoreOutput && NumBytesLeft > 0)
		{
			bAnyHasMoreOutput = false;
			for (FEndingChannel& Channel : EndingChannels)
			{
				if (!Channel.bHasMoreOutput || NumBytesLeft == 0)
				{
					continue;
				}
				const int32 MaxBytes = FMath::Min(MaxOutputBytesPerFlush, NumBytesLeft);
				TArray<uint8> Bytes;
				Channel.ExitCode = Channel.Process->ReadOutput(MaxBytes, Bytes);
				NumBytesLeft -= Bytes.Num();
				if (!Bytes.IsEmpty())
				{
					FAgentProcessEvent Event;
					Event.Kind = OutputKind;
					Event.ChannelId = Channel.Id;
					Event.Base64 = FBase64::Encode(Bytes);
					PushEvent(Event);
				}
				Channel.bHasMoreOutput = !Channel.ExitCode.IsSet() && Bytes.Num() == MaxBytes;
				bAnyHasMoreOutput |= Channel.bHasMoreOutput;
			}
		}
		for (FEndingChannel& Channel : EndingChannels)
		{
			if (!Channel.ExitCode.IsSet())
			{
				Channel.Process->Close();
			}
			FAgentProcessEvent Event;
			Event.Kind = ExitedKind;
			Event.ChannelId = Channel.Id;
			Event.Code = Channel.ExitCode.Get(SwitchedAwayExitCode);
			if (Channel.ExitCode.IsSet())
			{
				// The host closed every other agent, so their standard error does not explain the exit.
				Event.Stderr = FindStandardErrorTail(*Channel.Process);
			}
			PushEvent(Event);
		}
		ChannelsById.Empty();
	}

	void FAgentProcessHost::SetConfig(FConfig InConfig)
	{
		EndAllChannels();
		Config = MoveTemp(InConfig);
		LoggedMcpServers.Reset();
	}

	void FAgentProcessHost::HandleEnvironment(const FString& RequestId)
	{
		FAgentProcessEvent Event;
		Event.Kind = EnvironmentKind;
		Event.RequestId = RequestId;
		// The agent can start in a different working directory, so send an absolute project path.
		Event.WorkingDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		Event.McpServersRawJson = GetMcpServersRawJson();
		if (Config.Agent.IsSet())
		{
			// The page only needs to tell agents apart, so it gets a hash, not the command line.
			const FUtf8String Agent = Config.Agent->ToJsonUtf8(/*bPrettyPrint=*/false);
			Event.AgentKey = FSHA1::HashBuffer(*Agent, Agent.Len()).ToString();
		}
		PushEvent(Event);
	}

	FString FAgentProcessHost::GetMcpServersRawJson()
	{
		// An empty list in configuration is a choice, so only a missing one falls back.
		if (!Config.McpServersRawJson.IsEmpty())
		{
			return Config.McpServersRawJson;
		}
		const TOptional<FString> EditorMcpServers =
			FindEditorMcpServers ? FindEditorMcpServers() : TOptional<FString>();
		// The editor's MCP server can start or stop between requests.
		const FString McpServersToLog = EditorMcpServers.Get(FString());
		if (!LoggedMcpServers.IsSet()
			|| !LoggedMcpServers.GetValue().Equals(McpServersToLog, ESearchCase::CaseSensitive))
		{
			LoggedMcpServers = McpServersToLog;
			if (EditorMcpServers.IsSet())
			{
				UE_LOGF(
					LogAIAssistant, Display,
					"The agent is given the editor's MCP server: %ls",
					*EditorMcpServers.GetValue());
			}
			else
			{
				UE_LOGF(
					LogAIAssistant, Warning,
					"The agent has no editor tools, because this host has no MCP server running. To "
					"give agents editor tools, start the server under Editor Preferences > Agentic "
					"Workflows > Model Context Protocol, then start a new conversation. If another "
					"editor uses the configured port, set a free port there first. A "
					"-ModelContextProtocolPort=N launch argument overrides that setting.");
			}
		}
		return EditorMcpServers.Get(NoMcpServers);
	}

	void FAgentProcessHost::HandleOpen(const FString& RequestId)
	{
		if (!Config.Agent.IsSet())
		{
			UE_LOGF(
				LogAIAssistant, Error,
				"The assistant web page asked for an agent, and none is configured.");
			FAgentProcessEvent Event;
			Event.Kind = ErrorKind;
			Event.RequestId = RequestId;
			Event.Message = TEXT("No agent is configured.");
			PushEvent(Event);
			return;
		}

		if (ChannelsById.Num() >= MaxOpenChannels)
		{
			UE_LOGF(
				LogAIAssistant, Warning,
				"Refused to open an agent, because %d are already open.", ChannelsById.Num());
			FAgentProcessEvent Event;
			Event.Kind = ErrorKind;
			Event.RequestId = RequestId;
			Event.Message = TEXT("Too many agents are open. Close one and try again.");
			PushEvent(Event);
			return;
		}

		TValueOrError<TSharedRef<IAgentProcess>, FString> Process =
			ProcessFactory(*Config.Agent);
		if (Process.HasError())
		{
			UE_LOGF(LogAIAssistant, Error, "Could not open the agent: %ls", *Process.GetError());
			// Launch errors can include local paths. Send the page a fixed message.
			FAgentProcessEvent Event;
			Event.Kind = ErrorKind;
			Event.RequestId = RequestId;
			Event.Message =
				TEXT("The configured agent could not be started. The editor log says why.");
			PushEvent(Event);
			return;
		}

		// Write and Close accept calls from every frame. Random channel IDs prevent
		// a frame from deriving the IDs of other channels.
		const FString ChannelId = FGuid::NewGuid().ToString(EGuidFormats::DigitsLower);
		ChannelsById.Add(ChannelId, Process.StealValue());

		FAgentProcessEvent Event;
		Event.Kind = OpenedKind;
		Event.RequestId = RequestId;
		Event.ChannelId = ChannelId;
		PushEvent(Event);
	}

	void FAgentProcessHost::HandleWrite(const FString& ChannelId, const FString& Payload)
	{
		TSharedRef<IAgentProcess>* Process = ChannelsById.Find(ChannelId);
		if (Process == nullptr)
		{
			// The page controls how often it writes to a closed channel, so log at Verbose.
			UE_LOGF(
				LogAIAssistant, Verbose,
				"Discarded a write to agent channel \"%ls\", which is not open.",
				*ChannelId.Left(32));
			return;
		}

		const auto PayloadUtf8 = StringCast<UTF8CHAR>(*Payload, Payload.Len());
		if (!(*Process)->Write(
				TConstArrayView<uint8>(
					reinterpret_cast<const uint8*>(PayloadUtf8.Get()), PayloadUtf8.Length())))
		{
			// The process logs input overflow. An ordinary write after exit needs only Verbose.
			UE_LOGF(
				LogAIAssistant, Verbose,
				"Discarded a write to agent channel \"%ls\", whose agent has ended.", *ChannelId);
		}
	}

	void FAgentProcessHost::HandleClose(const FString& ChannelId)
	{
		TSharedRef<IAgentProcess>* Process = ChannelsById.Find(ChannelId);
		if (Process == nullptr)
		{
			return;
		}
		(*Process)->Close();
		// Explicit closure discards pending output and suppresses further events for this channel.
		ChannelsById.Remove(ChannelId);
	}

	void FAgentProcessHost::FlushOutput()
	{
		if (ChannelsById.IsEmpty())
		{
			return;
		}
		// Output goes to whatever page the browser shows, and a redirect can replace the page and
		// run its scripts before its load completes, so check the page before each flush. A host
		// that another host replaced can no longer receive the page's writes or closes.
		const UAIAssistantAgentProcessDelegate* Delegate = AgentProcessDelegate.Get();
		if (!Delegate || !Delegate->IsAttached(AgentProcessDelegateAttachment)
			|| !Delegate->IsShowingAllowedPage())
		{
			CloseAllChannels();
			return;
		}
		for (auto ChannelIterator = ChannelsById.CreateIterator();
			ChannelIterator;
			++ChannelIterator)
		{
			if (FlushChannel(ChannelIterator.Key(), *ChannelIterator.Value()))
			{
				ChannelIterator.RemoveCurrent();
			}
		}
	}

	bool FAgentProcessHost::FlushChannel(
		const FString& ChannelId, IAgentProcess& Process)
	{
		TArray<uint8> Bytes;
		const TOptional<int32> ExitCode = Process.ReadOutput(MaxOutputBytesPerFlush, Bytes);
		if (!Bytes.IsEmpty())
		{
			FAgentProcessEvent Event;
			Event.Kind = OutputKind;
			Event.ChannelId = ChannelId;
			Event.Base64 = FBase64::Encode(Bytes);
			PushEvent(Event);
		}
		if (!ExitCode.IsSet())
		{
			return false;
		}

		FAgentProcessEvent Event;
		Event.Kind = ExitedKind;
		Event.ChannelId = ChannelId;
		Event.Code = ExitCode.GetValue();
		// An agent that the process canceled for unread input reports its lines too, because the
		// host cannot tell that exit from the agent's own.
		Event.Stderr = FindStandardErrorTail(Process);
		PushEvent(Event);
		return true;
	}

	void FAgentProcessHost::PushEvent(const FAgentProcessEvent& Event)
	{
		// The receiving page can be loading and have no event handler registered.
		WebJavaScriptExecutor.ExecuteJavaScript(FString::Printf(
			TEXT("%s?.%s?.(%s);"),
			*FWebApi::WebApiObjectName,
			*OnAgentProcessEventFunctionName,
			*Event.ToJson(false /* bPrettyPrint */)));
	}
}
