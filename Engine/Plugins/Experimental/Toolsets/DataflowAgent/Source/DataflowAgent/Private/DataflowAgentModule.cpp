// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataflowAgentModule.h"

#include "DataflowAgentToolset.h"
#include "Misc/CoreDelegates.h"
#include "ToolsetRegistry/UToolsetRegistry.h"

DEFINE_LOG_CATEGORY(LogDataflowAgent);

#define LOCTEXT_NAMESPACE "FDataflowAgentModule"

void FDataflowAgentModule::StartupModule()
{
	UToolsetRegistry::RegisterToolsetClass(UDataflowAgentToolset::StaticClass());
}

void FDataflowAgentModule::ShutdownModule()
{
	UToolsetRegistry::UnregisterToolsetClass(UDataflowAgentToolset::StaticClass());
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FDataflowAgentModule, DataflowAgent)
