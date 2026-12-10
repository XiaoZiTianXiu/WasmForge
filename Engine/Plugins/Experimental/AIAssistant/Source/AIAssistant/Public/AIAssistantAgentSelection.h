// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Serialization/JsonSerializable.h"
#include "Serialization/JsonSerializerMacros.h"

namespace UE::AIAssistant
{
	// One entry of the page's agent selector. The page reads these names, so keep them aligned
	// with its setAvailableAgents handler.
	struct FAvailableAgent : public FJsonSerializable
	{
		// "eda", "claude-code", "codex", "cursor", "opencode", "antigravity" or "custom".
		FString Id;
		FString Label;
		// "eda" for the assistant service, "acp" for an agent the editor starts.
		FString Kind;
		// Whether the page may offer the agent. An agent that needs approval is selectable, and the
		// editor asks the user before switching to it.
		bool bSelectable = false;
		// Why the agent is not ready, such as how to install it. Omitted when there is nothing to add.
		TOptional<FString> StatusText;
		// What StatusText describes, for the page to word itself: "not_found", "refused", "not_approved"
		// or "no_command". Omitted when the agent is ready.
		TOptional<FString> Status;

		BEGIN_JSON_SERIALIZER
			JSON_SERIALIZE("id", Id);
			JSON_SERIALIZE("label", Label);
			JSON_SERIALIZE("kind", Kind);
			JSON_SERIALIZE("selectable", bSelectable);
			JSON_SERIALIZE_OPTIONAL("statusText", StatusText);
			JSON_SERIALIZE_OPTIONAL("status", Status);
		END_JSON_SERIALIZER
	};

	// Argument of the page's setAvailableAgents.
	struct FAvailableAgents : public FJsonSerializable
	{
		// The service first, then the presets in the order the settings list them.
		TArray<FAvailableAgent> Agents;
		// ID, from Agents, of the agent the panel runs now. The page changes mode when this changes.
		FString SelectedId;
		// ID, from Agents, of the agent the settings ask for: "eda" while external-agent mode is off,
		// otherwise the chosen preset. It differs from SelectedId while that agent waits for approval,
		// is not installed or has no command, or while a switch waits for a turn to end.
		FString RequestedAgentId;
		// Set when the configuration file names an agent, which the selector cannot change.
		TOptional<FString> LockedReason;

		BEGIN_JSON_SERIALIZER
			JSON_SERIALIZE_ARRAY_SERIALIZABLE("agents", Agents, FAvailableAgent);
			JSON_SERIALIZE("selectedId", SelectedId);
			JSON_SERIALIZE("requestedAgentId", RequestedAgentId);
			JSON_SERIALIZE_OPTIONAL("lockedReason", LockedReason);
		END_JSON_SERIALIZER
	};
}
