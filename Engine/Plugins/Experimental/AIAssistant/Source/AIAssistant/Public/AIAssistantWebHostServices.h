// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Async/Future.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"

#include "ToolsetRegistry/ToolCallContext.h"

#include "AIAssistantAgentSelection.h"
#include "AIAssistantAssetTypes.h"
#include "AIAssistantCurrentConfig.h"
#include "AIAssistantStagingBackend.h"
#include "AIAssistantToolAccessPreference.h"

class FDragDropEvent;

namespace UE::ToolsetRegistry
{
	class FToolsetRegistry;
}

namespace UE::AIAssistant
{
	class FAgentProcessHost;
	class IHostSignIn;

	struct FWebHostServices
	{
		TFunction<EAIAssistantToolAccessPreference()> GetDefaultToolAccessPreference = []() { return EAIAssistantToolAccessPreference::None; };
		TFunction<TSharedPtr<IAgentStagingBackend>(const FString&)> CreateStagingBackend;
		TFunction<void()> PrepareSuccessfulToolCompletion;
		TFunction<TOptional<TArray<FAssistantAssetRef>>(const FDragDropEvent&)> GetDroppedAssets;
		TFunction<void(const FString&)> RevealAsset;
		// Optional factory for the page's agent process host. An unset factory disables the binding.
		TFunction<TUniquePtr<FAgentProcessHost>()> CreateAgentProcessHost;
		// Describes the host's MCP server for agents, or returns unset when no server is running.
		TFunction<TOptional<FString>()> FindEditorMcpServers;
		// Shows a Content Browser folder, such as /Game/Foo. An unset function disables folder links.
		TFunction<void(const FString&)> RevealFolder;
		// Shows a file or folder on disk in the platform file browser. An unset function disables file links.
		TFunction<void(const FString&)> RevealFile;
		TFunction<TOptional<FAssistantAssetInfo>(const FString&)> GetAssetInfo;

		// Lists the agents the page can switch between, selecting the one RunningAgent names or the
		// assistant service when it is unset. Unset functions leave a page without agent selection,
		// so an agent change replaces the browser.
		// An empty list sends nothing.
		TFunction<FAvailableAgents(const TOptional<FExternalAgentLaunch>& RunningAgent)> GetAvailableAgents;
		// Applies the agent the user picks in the page, by its ID in GetAvailableAgents. The switch
		// follows from the settings change, so it can wait for approval or a running turn.
		TFunction<void(const FString&)> SelectAgent;
		TFunction<TFuture<TValueOrError<FString, FString>>(const FString&, const FString&, UE::ToolsetRegistry::FToolCallContext)> ExecuteTool;
		TSharedPtr<UE::ToolsetRegistry::FToolsetRegistry> ToolsetRegistry;
		// Agent environment name to report to the backend. When empty, the name follows the
		// UEFN mode: UEFN or UE.
		FString AgentEnvironmentName;
		// The host's own sign-in. When unset, the frontend always runs its own sign-in.
		TSharedPtr<IHostSignIn> HostSignIn;
	};
}
