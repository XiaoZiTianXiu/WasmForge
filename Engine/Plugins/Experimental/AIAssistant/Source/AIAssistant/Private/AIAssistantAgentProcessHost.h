// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Map.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Optional.h"
#include "Serialization/JsonSerializable.h"
#include "Serialization/JsonSerializerMacros.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "ToolsetRegistry/DelegateHandle.h"
#include "UObject/WeakObjectPtr.h"

#include "AIAssistantAgentProcess.h"
#include "AIAssistantConfig.h"
#include "AIAssistantWebJavaScriptExecutor.h"

class UAIAssistantAgentProcessDelegate;

namespace UE::AIAssistant
{
	// Agent event serialized for the web page. Unset optional fields are omitted from JSON.
	struct FAgentProcessEvent : public FJsonSerializable
	{
		// "environment", "opened", "output", "exited", or "error".
		FString Kind;
		// Matches "environment", "opened" and "error" replies to the page's pending request
		// promise.
		TOptional<FString> RequestId;
		// The channel this concerns. Absent on an "error" raised before a channel existed.
		TOptional<FString> ChannelId;
		// Base64 stdout bytes on "output". The page decodes text as a stream to preserve
		// characters split across events.
		TOptional<FString> Base64;
		// The agent's return code, on "exited".
		TOptional<int32> Code;
		// The last lines the agent wrote to its standard error, on "exited". Unset when the agent
		// wrote none, and for an agent that the host closed on an agent switch. The page shows the
		// lines as the reason the agent ended. The lines can include user prompts, so the page must
		// keep them out of its console, which the editor logs at Display.
		TOptional<FString> Stderr;
		// What went wrong, on "error".
		TOptional<FString> Message;
		// Absolute project directory for resolving relative paths in the agent session, on
		// "environment".
		TOptional<FString> WorkingDirectory;
		// Hash of the configured agent's command and arguments, on "environment". The page compares
		// it with the key saved alongside its options before it starts an agent. Unset when no
		// agent is configured.
		TOptional<FString> AgentKey;
		// JSON array of configured MCP descriptors or of the editor's running MCP server, on "environment".
		// Omitted from JSON when empty.
		FString McpServersRawJson;

		BEGIN_JSON_SERIALIZER
			JSON_SERIALIZE("kind", Kind);
			JSON_SERIALIZE_OPTIONAL("requestId", RequestId)
			JSON_SERIALIZE_OPTIONAL("channelId", ChannelId)
			JSON_SERIALIZE_OPTIONAL("base64", Base64)
			JSON_SERIALIZE_OPTIONAL("code", Code)
			JSON_SERIALIZE_OPTIONAL("stderr", Stderr)
			JSON_SERIALIZE_OPTIONAL("message", Message)
			JSON_SERIALIZE_OPTIONAL("workingDirectory", WorkingDirectory)
			JSON_SERIALIZE_OPTIONAL("agentKey", AgentKey)
			JSON_SERIALIZE_RAW_JSON_STRING("mcpServers", McpServersRawJson)
		END_JSON_SERIALIZER
	};

	// Describes the editor's MCP server as an ACP server array, or returns unset when no server is
	// running. The host logs the array and sends it to the page unchecked, so it must be valid JSON and hold
	// no credentials.
	using FEditorMcpServersFinder = TFunction<TOptional<FString>()>;

	// Starts the configured agent and forwards its output to the web page. Page calls arrive through
	// the browser window's page object, which the host attaches to while it exists.
	// Use only on the game thread. Page callbacks and the flush ticker run there, so the channel
	// map takes no lock.
	class FAgentProcessHost
	{
	public:
		FAgentProcessHost(
			IWebJavaScriptExecutor& InWebJavaScriptExecutor,
			UAIAssistantAgentProcessDelegate& InAgentProcessDelegate,
			FConfig InConfig,
			FAgentProcessFactory InProcessFactory,
			FSimpleMulticastDelegate& UnbindDelegate = FCoreDelegates::OnPreExit,
			FEditorMcpServersFinder InFindEditorMcpServers = {});

		FAgentProcessHost(const FAgentProcessHost&) = delete;
		FAgentProcessHost& operator=(const FAgentProcessHost&) = delete;

		~FAgentProcessHost();

		// Deliver what the agents have produced since the last flush, up to
		// MaxOutputBytesPerFlush from each.
		//
		// The ticker calls this method. Tests can call it directly.
		void FlushOutput();

		// Close all channels without output or exit events. Use when replacing a page whose
		// in-memory channel IDs will be lost.
		void CloseAllChannels();

		// End all channels, telling the page each one exited. Use when the page stays but its channels'
		// agent no longer runs.
		void EndAllChannels();

		// End all channels, telling the page each one exited, and run the agent that InConfig names
		// from the next Open. Environment then reports that agent's key, so the page does not resume
		// a session of the previous one.
		void SetConfig(FConfig InConfig);

		const FConfig& GetConfig() const { return Config; }

		// Cap bytes per agent per flush to bound encoding and marshaling work on the game thread.
		static const int32 MaxOutputBytesPerFlush;

		// Cap the output sent when all channels end, across all of them, so agents that keep writing
		// cannot hold the editor.
		static const int32 MaxOutputBytesWhenEndingChannels;

		// Reported for a channel the editor ended because the user switched agents, including an agent
		// that exited while output past MaxOutputBytesWhenEndingChannels was still unread.
		static const int32 SwitchedAwayExitCode;

		// Any frame can call Open, but only the main frame learns the channel IDs it needs to
		// close agents. Bound the agents another frame can leave running.
		static const int32 MaxOpenChannels;

		// Function the assistant web page implements to receive these events.
		static const FString OnAgentProcessEventFunctionName;

	private:
		void HandleEnvironment(const FString& RequestId);
		void HandleOpen(const FString& RequestId);
		void HandleWrite(const FString& ChannelId, const FString& Payload);
		void HandleClose(const FString& ChannelId);

		// Deliver one channel's output. Returns whether its agent has ended, which is when the
		// caller drops the channel.
		bool FlushChannel(const FString& ChannelId, IAgentProcess& Process);

		// Detach from the page object before editor shutdown destroys UObjects. Also safe to call
		// from the host destructor after that.
		void Shutdown();

		void PushEvent(const FAgentProcessEvent& Event);

		FString GetMcpServersRawJson();

		IWebJavaScriptExecutor& WebJavaScriptExecutor;
		FConfig Config;
		FAgentProcessFactory ProcessFactory;
		FEditorMcpServersFinder FindEditorMcpServers;
		// The MCP server array last logged, or an empty string after logging that there was none.
		// Unset until the first environment request after construction or SetConfig. Each session
		// requests the environment again, so the host logs an answer only when it differs.
		TOptional<FString> LoggedMcpServers;
		// The browser window owns the page object, and it can be collected first during shutdown.
		TWeakObjectPtr<UAIAssistantAgentProcessDelegate> AgentProcessDelegate;
		uint64 AgentProcessDelegateAttachment = 0;
		TMap<FString, TSharedRef<IAgentProcess>> ChannelsById;
		FTSTicker::FDelegateHandle FlushTickerHandle;
		UE::ToolsetRegistry::FDelegateHandleRaii UnbindDelegateHandle;
	};
}
