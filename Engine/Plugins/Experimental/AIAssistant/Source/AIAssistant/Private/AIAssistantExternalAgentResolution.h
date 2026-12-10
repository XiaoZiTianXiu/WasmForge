// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/UnrealString.h"
#include "Misc/Optional.h"

#include "AIAssistantConfig.h"
#include "AIAssistantCurrentConfig.h"

namespace UE::AIAssistant
{
	// Preserves the agent Config names, and otherwise takes the command from SettingsAgent. Removes
	// any external-agent mode parameter from the URL: pages boot from the editor's agent report.
	FConfig ResolveExternalAgent(FConfig Config, const TOptional<FExternalAgentLaunch>& SettingsAgent);

	// Removes every external-agent mode parameter from the query. The fragment stays at the end.
	FString RemoveExternalAgentModeUrlParameter(const FString& Url);
}
